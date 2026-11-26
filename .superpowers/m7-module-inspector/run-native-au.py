"""Current inspector slice: process-local AU checks, no installation or devices."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess
import sys

root = Path.cwd()
output = root / "outputs/validation/m7-inspector-2026-11-11/native-au"
output.mkdir(parents=True, exist_ok=True)
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def files(folder):
    return {str(p.relative_to(folder)): digest(p) for p in sorted(folder.rglob("*"))
            if p.is_file() and p.name != ".DS_Store"}
records = []
for configuration in ("debug", "release", "asan", "tsan"):
    build = root / f"build/desktop-amp-{configuration}"
    prefix = "BESSEL_DESKTOP_STAGE_DIR:PATH="
    stage = next(Path(line[len(prefix):]) for line in (build / "CMakeCache.txt").read_text().splitlines()
                 if line.startswith(prefix))
    component = stage / "BESSEL Development.component"
    probe = build / "bin/bessel_au_format_probe"
    before = files(component)
    command = [str(probe), str(component)]
    run = subprocess.run(command, capture_output=True, text=True, timeout=120)
    log = output / f"{configuration}.log"
    log.write_text("STDOUT\n" + run.stdout + "\nSTDERR\n" + run.stderr)
    records.append({"configuration": configuration, "command": command, "exitCode": run.returncode,
                    "probeSha256": digest(probe), "componentFiles": before,
                    "artifactDrift": before != files(component), "logSha256": digest(log)})
    print(configuration, "exit", run.returncode, flush=True)
report = {"recordedAt": datetime.now(timezone.utc).isoformat(), "runs": records,
          "scope": "process-local AU offline smoke/state recovery; no DAW/device/install"}
report["exitCode"] = int(any(r["exitCode"] or r["artifactDrift"] for r in records))
(output / "results.json").write_text(json.dumps(report, indent=2) + "\n")
sys.exit(report["exitCode"])
