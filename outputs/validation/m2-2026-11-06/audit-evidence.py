#!/usr/bin/env python3
"""Audit retained final M2 command logs, test outputs and source identities."""
from datetime import datetime
import difflib
import hashlib
import json
from pathlib import Path
import re
import shutil

ROOT = Path(__file__).resolve().parents[3]
OUT = Path(__file__).resolve().parent

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def build_input(name):
    return name.startswith(("include/", "src/", "tests/", "tools/", "cmake/", "third_party/")) or name in ("CMakeLists.txt", "CMakePresets.json")

verification = json.loads((OUT / "verification.json").read_text())
assert verification["exitCode"] == 0 and verification["sourceDrift"] == []
start = json.loads((OUT / "verification-start-manifest.json").read_text())
current = json.loads((OUT / "source-manifest.json").read_text())
assert all(start.get(name) == current.get(name) == digest(ROOT / name)
           for name in start.keys() | current.keys() if build_input(name))
reviewed = json.loads((OUT / "review/final-reviewed-source.json").read_text())["sha256"]
assert all(digest(ROOT / name) == value == start[name] for name, value in reviewed.items())

records = [json.loads(line) for line in (OUT / "commands.jsonl").read_text().splitlines()]
summary = {"generatedAt": datetime.now().astimezone().isoformat(), "exitCode": 0,
           "reviewedBuildInputsMatch": True, "configs": {}}
for preset in verification["presets"]:
    commands = []
    for action in ("configure", "build", "test"):
        record = next(item for item in reversed(records) if item["label"] == f"{preset}-{action}")
        assert record["exitCode"] == 0
        path = OUT / record["log"]
        assert digest(path) == record["logSha256"]
        log = path.read_text()
        assert not re.search(r"warning:|runtime error:|ERROR: AddressSanitizer|WARNING: ThreadSanitizer", log, re.I)
        if action == "test":
            assert "100% tests passed, 0 tests failed out of 12" in log
        commands.append(record)
    test_log = ROOT / "build" / preset / "Testing/Temporary/LastTest.log"
    text = test_log.read_text()
    groups = re.findall(r"(\d+) cases, (\d+) failures", text)
    assert len(groups) == 11 and sum(int(count) for count, _ in groups) == 55
    assert all(int(failed) == 0 for _, failed in groups)
    assert text.count("Test Passed.") == 12 and not re.search(r"\bskipped\b", text, re.I)
    assert re.search(r"Ran 15 tests in", text) and "\nOK\n" in text
    copy = OUT / f"{preset}-all-tests.log"
    shutil.copy2(test_log, copy)
    stress = {}
    for name in ("prepared", "async-worker"):
        path = OUT / "stress" / preset / f"{name}.json"
        report = json.loads(path.read_text())
        assert report["result"] == "PASS" and report["iterations"] == 10000
        assert report["accepted"] == report["terminalReceipts"] == 10001
        assert report["createdProcessors"] == report["destroyedProcessors"]
        assert report["peakLiveProcessors"] <= report["repositoryCapacity"] == 6
        assert report["rtForbiddenOperations"] == 0 and report["callbacks"] > 0 and report["snapshots"] > 0
        stress[name] = {"sha256": digest(path), "report": report}
    summary["configs"][preset] = {"commands": commands, "cppCases": 55, "cliCases": 15,
                                    "ctestPassed": 12, "skipped": 0, "fullTestLogSha256": digest(copy), "stress": stress}

baseline = json.loads((OUT / "baseline.json").read_text())["files"]
diff = []
for name in sorted(current.keys() | baseline.keys()):
    if current.get(name) == baseline.get(name):
        continue
    before = ROOT / ".superpowers/m2/baseline-source" / name
    after = ROOT / name
    try:
        old = before.read_text().splitlines(keepends=True) if before.exists() else []
        new = after.read_text().splitlines(keepends=True) if after.exists() else []
        diff.extend(difflib.unified_diff(old, new, fromfile=f"baseline/{name}", tofile=f"current/{name}"))
    except UnicodeError:
        diff.append(f"Binary difference: {name}\n")
(OUT / "source.diff").write_text("".join(diff))
shutil.copy2(ROOT / ".superpowers/m2/review-report.md", OUT / "review/report.md")
summary["sourceDiffSha256"] = digest(OUT / "source.diff")
summary["sourceManifestSha256"] = digest(OUT / "source-manifest.json")
(OUT / "evidence-summary.json").write_text(json.dumps(summary, indent=2) + "\n")
print("PASS: final four configurations, 55 C++ + 15 CLI each, eight 10000-request stress reports, source/review identity")
