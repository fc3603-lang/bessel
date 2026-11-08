"""Isolated review probe: state tests must preserve preexisting temp content."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[4]
review = Path(__file__).resolve().parent
binary = root / "build/core-debug/bin/bessel_core_tests"
cases = [
    ("state_sha_assets_atomic_real_readback", "bessel-m3-state-test"),
    ("state_atomic_preserves_foreign_colliding_temporary_file", "bessel-m3-collision"),
]
records = []
for case, directory in cases:
    isolated = Path(tempfile.mkdtemp(prefix="review-owned-tmp-", dir=review))
    foreign = isolated / directory
    foreign.mkdir()
    sentinel = foreign / "preexisting-review-sentinel.txt"
    sentinel.write_text("PREEXISTING CONTENT MUST SURVIVE\n")
    command = [str(binary), "--case", case]
    result = subprocess.run(command, env=dict(os.environ, TMPDIR=str(isolated)),
                            cwd=root, capture_output=True, text=True)
    log = review / (case + "-ownership.log")
    log.write_text("STDOUT\n" + result.stdout + "STDERR\n" + result.stderr)
    records.append({"command": command, "cwd": str(root), "TMPDIR": str(isolated),
                    "exitCode": result.returncode, "sentinelPreserved": sentinel.exists(),
                    "sentinel": str(sentinel), "log": str(log),
                    "logSha256": hashlib.sha256(log.read_bytes()).hexdigest()})
report = {"binarySha256": hashlib.sha256(binary.read_bytes()).hexdigest(), "records": records}
(review / "temp-ownership-result.json").write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps(report, indent=2))
raise SystemExit(0 if all(r["exitCode"] == 0 and r["sentinelPreserved"] for r in records) else 1)
