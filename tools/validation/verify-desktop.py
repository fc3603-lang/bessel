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
    parser.add_argument("--user-assets", action="store_true",
                        help="Require authorized local model/IR tests in desktop-amp presets")
    parser.add_argument("--presets", nargs="+", default=["desktop-macos-debug", "desktop-macos-release"],
                        choices=["desktop-macos-debug", "desktop-macos-release",
                                 "desktop-macos-asan", "desktop-macos-tsan",
                                 "desktop-amp-debug", "desktop-amp-release",
                                 "desktop-amp-asan", "desktop-amp-tsan"])
    args = parser.parse_args()
    if args.user_assets and not any(p.startswith("desktop-amp-") for p in args.presets):
        parser.error("--user-assets requires a desktop-amp-* preset")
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
            configure = ["cmake", "--preset", preset]
            if preset.startswith("desktop-amp-"):
                configure += ["-DBESSEL_TEST_USER_ASSETS=" + ("ON" if args.user_assets else "OFF")]
                if args.user_assets:
                    configure += ["-DBESSEL_USER_NAM_FIXTURE=" + str(ROOT / "assets/local/2026-11-10/Deluxe Reverb.nam"),
                                  "-DBESSEL_USER_IR_FIXTURE=" + str(ROOT / "assets/local/2026-11-10/Mesa_OS_4x12_57_m160.wav")]
            for label, command in [
                ("configure", configure),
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
                                    "third_party/", "assets/")) or name in ("CMakeLists.txt", "CMakePresets.json")
        drift = sorted(name for name in start.keys() | end.keys()
                       if build_input(name) and start.get(name) != end.get(name))
        status = int(bool(status or drift))
        (output / "verification.json").write_text(json.dumps({
            "recordedAt": datetime.now(timezone.utc).isoformat(), "exitCode": status,
            "presets": args.presets, "completedPresets": completed, "sourceDrift": drift,
            "scope": "isolated desktop adapters, editor and offline native format tests; actual asset tests only when explicitly enabled; no DAW/device acceptance",
        }, indent=2) + "\n")
    print(f"Evidence: {output}")
    return status


if __name__ == "__main__":
    raise SystemExit(main())
