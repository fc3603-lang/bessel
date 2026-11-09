#!/usr/bin/env python3
"""Build and test isolated macOS desktop adapters; never open a device or DAW."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--presets", nargs="+", default=["desktop-macos-debug", "desktop-macos-release"],
                        choices=["desktop-macos-debug", "desktop-macos-release",
                                 "desktop-macos-asan", "desktop-macos-tsan"])
    args = parser.parse_args()
    if sys.platform != "darwin":
        parser.error("these desktop presets require macOS")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if (output / "verification-start-manifest.json").exists():
        parser.error("choose a fresh evidence directory")
    recorder = [sys.executable, str(ROOT / "tools/validation/capture-run.py"),
                "--output", str(output)]

    def snapshot():
        subprocess.run(recorder + ["--snapshot"], cwd=ROOT, check=True)
        return json.loads((output / "source-manifest.json").read_text())

    start = snapshot()
    (output / "verification-start-manifest.json").write_text(json.dumps(start, indent=2) + "\n")
    status, completed = 0, []
    try:
        for preset in args.presets:
            for label, command in [
                ("configure", ["cmake", "--preset", preset]),
                ("build", ["cmake", "--build", "--preset", preset]),
                ("test", ["ctest", "--preset", preset, "--no-tests=error", "--output-on-failure"]),
            ]:
                subprocess.run(recorder + ["--label", f"{preset}-{label}", "--"] + command,
                               cwd=ROOT, check=True)
            cache = ROOT / "build" / preset / "CMakeCache.txt"
            prefix = "BESSEL_DESKTOP_STAGE_DIR:PATH="
            stage = next(Path(line[len(prefix):]) for line in cache.read_text().splitlines()
                         if line.startswith(prefix))
            shutil.copyfile(stage / "stage-report.json", output / f"{preset}-stage-report.json")
            completed.append(preset)
    except (subprocess.CalledProcessError, OSError, StopIteration) as error:
        print(str(error), file=sys.stderr)
        status = 1
    finally:
        end = snapshot()
        def build_input(name):
            return name.startswith(("include/", "src/", "adapters/", "tests/", "tools/", "cmake/",
                                    "third_party/")) or name in ("CMakeLists.txt", "CMakePresets.json")
        drift = sorted(name for name in start.keys() | end.keys()
                       if build_input(name) and start.get(name) != end.get(name))
        status = int(bool(status or drift))
        (output / "verification.json").write_text(json.dumps({
            "recordedAt": datetime.now(timezone.utc).isoformat(), "exitCode": status,
            "presets": args.presets, "completedPresets": completed, "sourceDrift": drift,
            "scope": "isolated Utility adapters and offline native format tests; no DAW/device acceptance",
        }, indent=2) + "\n")
    print(f"Evidence: {output}")
    return status


if __name__ == "__main__":
    raise SystemExit(main())
