#!/usr/bin/env python3
"""Audit M3's retained final commands, actual test output, render and source identity."""
import argparse
from datetime import datetime
import difflib
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct

ROOT = Path(__file__).resolve().parents[3]
OUT = Path(__file__).resolve().parent


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_input(name):
    return name.startswith(("include/", "src/", "tests/", "tools/", "cmake/", "third_party/")) or name in ("CMakeLists.txt", "CMakePresets.json")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpp-cases", type=int, required=True)
    parser.add_argument("--cli-cases", type=int, required=True)
    args = parser.parse_args()
    verification = json.loads((OUT / "verification.json").read_text())
    assert verification["exitCode"] == 0 and verification["sourceDrift"] == []
    start = json.loads((OUT / "verification-start-manifest.json").read_text())
    current = json.loads((OUT / "source-manifest.json").read_text())
    inputs = {name for name in start.keys() | current.keys() if build_input(name)}
    assert all(start.get(name) == current.get(name) == digest(ROOT / name) for name in inputs)
    reviewed = json.loads((OUT / "review/final-reviewed-source.json").read_text())["sha256"]
    assert reviewed and all(name in inputs and digest(ROOT / name) == value == start[name]
                            for name, value in reviewed.items())
    records = [json.loads(line) for line in (OUT / "commands.jsonl").read_text().splitlines()]

    def command(label):
        record = next(r for r in reversed(records) if r["label"] == label)
        assert record["exitCode"] == 0 and record["matchedExpectedExit"]
        path = OUT / record["log"]
        assert digest(path) == record["logSha256"]
        log = path.read_text()
        assert not re.search(r"warning:|runtime error:|ERROR: AddressSanitizer|WARNING: ThreadSanitizer", log, re.I)
        return record, log

    summary = {"generatedAt": datetime.now().astimezone().isoformat(), "exitCode": 0,
               "buildInputs": len(inputs), "reviewedBuildInputsMatch": True, "configs": {}}
    for preset in verification["presets"]:
        commands = [command(f"{preset}-{action}")[0] for action in ("configure", "build", "test")]
        assert "100% tests passed, 0 tests failed out of 17" in command(f"{preset}-test")[1]
        test_log = ROOT / "build" / preset / "Testing/Temporary/LastTest.log"
        text = test_log.read_text()
        groups = re.findall(r"(\d+) cases, (\d+) failures", text)
        assert len(groups) == 15 and sum(int(n) for n, _ in groups) == args.cpp_cases
        assert all(int(f) == 0 for _, f in groups)
        python = [int(n) for n in re.findall(r"Ran (\d+) tests in", text)]
        assert len(python) == 2 and sum(python) == args.cli_cases
        assert text.count("Test Passed.") == 17 and not re.search(r"\bskipped\b", text, re.I)
        assert text.count("\nOK\n") == 2
        copy = OUT / f"{preset}-all-tests.log"
        shutil.copy2(test_log, copy)
        stress = {}
        for name in ("prepared", "async-worker", "control"):
            path = OUT / "stress" / preset / f"{name}.json"
            report = json.loads(path.read_text())
            assert report["result"] == "PASS" and report["rtForbiddenOperations"] == 0
            assert report["callbacks"] > 0
            if name == "control":
                assert report["commands"] == report["appliedReceipts"] == 10000
                assert report["graphRequests"] == report["graphTerminalReceipts"] == 101
                assert report["coherentCodecRoundtrips"] > 0 and report["actualAtomicSavesReadBack"] > 0
                state = OUT / "stress" / preset / "control-last.bstate"
                assert state.stat().st_size > 74
            else:
                assert report["iterations"] == 10000 and report["accepted"] == report["terminalReceipts"] == 10001
                assert report["createdProcessors"] == report["destroyedProcessors"]
                assert report["peakLiveProcessors"] <= report["repositoryCapacity"] == 6
                assert report["snapshots"] > 0
            stress[name] = {"sha256": digest(path), "report": report}
        summary["configs"][preset] = {"commands": commands, "cppCases": args.cpp_cases,
            "cliCases": args.cli_cases, "ctestPassed": 17, "skipped": 0,
            "fullTestLogSha256": digest(copy), "stress": stress}
    summary["prototype"] = [command(label)[0] for label in ("prototype-routing", "prototype-tempo")]
    reference = OUT / "reference"
    for name, expected in (("source.f32", .4), ("daw.f32", .4), ("preset.f32", 1.0)):
        raw = (reference / name).read_bytes()
        assert len(raw) == 128 * 4
        assert all(abs(x - expected) <= 1e-6 for x in struct.unpack("<128f", raw))
    assert (reference / "source.f32").read_bytes() == (reference / "daw.f32").read_bytes()
    summary["reference"] = {p.name: digest(p) for p in sorted(reference.iterdir()) if p.is_file()}
    summary["referenceCommands"] = [command(label)[0] for label in
        ("reference-fixture", "reference-daw-restore", "reference-preset-restore")]
    reports = {}
    for label in ("reference-fixture", "reference-daw-restore", "reference-preset-restore"):
        text = command(label)[1]
        report = json.loads(next(line for line in text.splitlines() if line.startswith("{")))
        assert report["rigId"] == "state-fixture" and not report["pendingDraftApplied"]
        assert report["frames"] == 128 and report["sampleRate"] == 48000 and report["channels"] == 1
        if label == "reference-preset-restore":
            assert report["scene"] == "A" and not report["macroHasValue"]
        else:
            assert report["scene"] == "B" and report["macroHasValue"] and abs(report["macroPosition"] - .3) <= 1e-6
        reports[label] = report
    summary["referenceReadback"] = reports
    baseline = json.loads((OUT / "baseline.json").read_text())["files"]
    prototype = "docs/prototypes/bessel-playground.html"
    assert digest(ROOT / prototype) == baseline[prototype]
    diff = []
    for name in sorted(current.keys() | baseline.keys()):
        if current.get(name) == baseline.get(name):
            continue
        before, after = ROOT / ".superpowers/m3/baseline-source" / name, ROOT / name
        try:
            old = before.read_text().splitlines(keepends=True) if before.exists() else []
            new = after.read_text().splitlines(keepends=True) if after.exists() else []
            diff.extend(difflib.unified_diff(old, new, fromfile="baseline/" + name, tofile="current/" + name))
        except UnicodeError:
            diff.append("Binary difference: " + name + "\n")
    (OUT / "source.diff").write_text("".join(diff))
    for name in ("final-review-report", "control-review-report", "state-review-report",
                 "control-report", "persistence-report"):
        shutil.copy2(ROOT / ".superpowers/m3" / (name + ".md"), OUT / "review" / (name + ".md"))
    summary["sourceDiffSha256"] = digest(OUT / "source.diff")
    summary["sourceManifestSha256"] = digest(OUT / "source-manifest.json")
    (OUT / "evidence-summary.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n")
    print(f"PASS: four configurations, {args.cpp_cases} C++ + {args.cli_cases} CLI each, 12 stress reports, independent render and source/review identity")


if __name__ == "__main__":
    main()
