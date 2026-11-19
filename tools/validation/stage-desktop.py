#!/usr/bin/env python3
"""Stage and ad-hoc sign generated macOS bundles without FileProvider metadata."""
import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(chunk)
    return result.hexdigest()


def copy_bundle(source, destination):
    """Copy generated file content/modes, without cloud/Finder extended attributes."""
    for path in [source, *sorted(source.rglob("*"))]:
        relative = path.relative_to(source)
        if path.name == ".DS_Store" or "_CodeSignature" in relative.parts:
            continue
        target = destination / relative
        if path.is_symlink():
            link = path.readlink()
            resolved = (path.parent / link).resolve()
            if link.is_absolute() or not resolved.is_relative_to(source.resolve()):
                raise ValueError(f"bundle symlink leaves generated bundle: {relative}")
            target.parent.mkdir(parents=True, exist_ok=True)
            target.symlink_to(link)
        elif path.is_dir():
            target.mkdir(parents=True, exist_ok=True)
        elif path.is_file():
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
            target.chmod(stat.S_IMODE(path.stat().st_mode))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--configuration", choices=("Debug", "Release"), required=True)
    parser.add_argument("--destination", type=Path, required=True)
    args = parser.parse_args()
    if sys.platform != "darwin":
        parser.error("macOS staging requires macOS codesign")
    build = args.build_dir.resolve()
    destination = args.destination.resolve()
    base = build / "adapters/juce"
    sources = {
        "AU": base / f"bessel_plugin_artefacts/{args.configuration}/AU/BESSEL Development.component",
        "VST3": base / f"bessel_vst_artefacts/{args.configuration}/VST3/BESSEL Development.vst3",
        # The MIDI-controlled (aumf) AU trial: staged for a manual Logic check, never installed.
        "AU MIDI": base / f"bessel_midi_au_artefacts/{args.configuration}/AU/BESSEL Development MIDI.component",
        "Standalone": base / f"bessel_standalone_artefacts/{args.configuration}/BESSEL Development.app",
    }
    for source in sources.values():
        if not source.is_dir():
            parser.error(f"build the generated bundle first: {source}")
        if destination.is_relative_to(source) or source.is_relative_to(destination):
            parser.error("staging destination overlaps a generated source bundle")
    marker = destination / ".bessel-stage-owner.json"
    owner = {"schemaVersion": 1, "buildDirectory": str(build)}
    if destination.exists():
        if not marker.is_file() or json.loads(marker.read_text()) != owner:
            parser.error("destination is not an owned stage for this build; choose a new directory")
    else:
        destination.mkdir(parents=True)
        with marker.open("x") as stream:
            json.dump(owner, stream)
    report = {"createdAt": datetime.now(timezone.utc).isoformat(), "buildDirectory": str(build),
              "destination": str(destination), "configuration": args.configuration,
              "scope": "local generated artifacts; ad-hoc development signing only",
              "sourceMetadataModified": False, "bundles": {}, "commands": []}

    def run(command):
        result = subprocess.run(command, capture_output=True, text=True, timeout=30)
        report["commands"].append({"argv": command, "exitCode": result.returncode,
                                   "stdout": result.stdout, "stderr": result.stderr})
        if result.returncode:
            raise RuntimeError(result.stderr or result.stdout or "command failed")
        return result.stdout

    try:
        for kind, source in sources.items():
            executable = source / "Contents/MacOS" / source.stem
            with tempfile.TemporaryDirectory(prefix=".bessel-prepare-", dir=destination) as scratch:
                prepared = Path(scratch) / source.name
                copy_bundle(source, prepared)
                run(["/usr/bin/codesign", "--force", "--sign", "-", "--timestamp=none", str(prepared)])
                run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(prepared)])
                final = destination / source.name
                old = Path(scratch) / "previous"
                if final.exists():
                    final.rename(old)
                try:
                    prepared.rename(final)
                except OSError:
                    if old.exists():
                        old.rename(final)
                    raise
            # Read back the published copy, not only the temporary staging input.
            run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(final)])
            plist = json.loads(run(["/usr/bin/plutil", "-convert", "json", "-o", "-",
                                    str(final / "Contents/Info.plist")]))
            report["bundles"][kind] = {
                "source": str(source), "path": str(final),
                "bundleId": plist.get("CFBundleIdentifier"),
                "version": plist.get("CFBundleShortVersionString"),
                "sourceExecutableSha256": digest(executable),
                "stagedExecutableSha256": digest(final / "Contents/MacOS" / source.stem),
                "signatureVerified": True,
            }
        report["exitCode"] = 0
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
        report.update(exitCode=1, error=str(error))
    (destination / "stage-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"exitCode": report["exitCode"], "destination": str(destination),
                      "bundles": len(report["bundles"]), "error": report.get("error")}))
    return report["exitCode"]


if __name__ == "__main__":
    raise SystemExit(main())
