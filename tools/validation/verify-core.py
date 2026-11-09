#!/usr/bin/env python3
"""Verify core/control/state behavior and retain commands, stress data and source hashes."""

import argparse
from datetime import datetime
import json
import os
from pathlib import Path
import subprocess
import sys
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--presets", nargs="+", choices=["core-debug", "core-release", "core-asan", "core-tsan"],
                        default=["core-debug", "core-release", "core-asan", "core-tsan"])
    args = parser.parse_args()
    run_id = datetime.now(ZoneInfo("Asia/Shanghai")).strftime("%Y%m%dT%H%M%S%f")
    output = (args.output or ROOT / "outputs/validation" / f"core-{run_id}").resolve()
    recorder = ROOT / "tools/validation/capture-run.py"
    base = [sys.executable, str(recorder), "--output", str(output)]

    def snapshot():
        subprocess.run(base + ["--snapshot"], cwd=ROOT, check=True)
        return json.loads((output / "source-manifest.json").read_text())

    start = snapshot()
    (output / "verification-start-manifest.json").write_text(json.dumps(start, indent=2) + "\n")
    status = 0
    try:
        for preset in args.presets:
            # The real concurrent stress cases write counters outside process.
            # Separate configurations so TSan does not overwrite Release data.
            environment = dict(os.environ, BESSEL_STRESS_REPORT_DIR=str(output / "stress" / preset))
            commands = [
                (f"{preset}-configure", ["cmake", "--preset", preset]),
                (f"{preset}-build", ["cmake", "--build", "--preset", preset]),
                (f"{preset}-test", ["ctest", "--preset", preset, "--no-tests=error", "--output-on-failure"]),
            ]
            for label, command in commands:
                subprocess.run(base + ["--label", label, "--"] + command, cwd=ROOT, check=True,
                               env=environment)
        for label, script in [("prototype-routing", "verify-routing.cjs"), ("prototype-tempo", "verify-tempo.cjs")]:
            subprocess.run(base + ["--label", label, "--", "node", f"docs/prototypes/{script}"], cwd=ROOT, check=True)
    except subprocess.CalledProcessError:
        status = 1
    finally:
        end = snapshot()
        # Documentation may be updated while preparing the report; code and
        # build/test inputs must be identical over a verification run.
        def is_build_input(name):
            return name.startswith(("include/", "src/", "adapters/", "tests/", "tools/", "cmake/", "third_party/")) or name in ("CMakeLists.txt", "CMakePresets.json")
        drift = sorted(name for name in start.keys() | end.keys()
                       if is_build_input(name) and start.get(name) != end.get(name))
        (output / "verification.json").write_text(json.dumps({"exitCode": 1 if status or drift else 0, "presets": args.presets,
            "sourceDrift": drift, "stressReports": {preset: f"stress/{preset}" for preset in args.presets},
            "scope": "core/control/state and stdlib desktop contracts, synthetic concurrent lifecycle; no device/host deadline claim"}, indent=2) + "\n")
        if drift:
            print("Build inputs changed during verification; rerun after edits settle.", file=sys.stderr)
            status = 1
    print(f"Evidence: {output}")
    return status


if __name__ == "__main__":
    raise SystemExit(main())
