"""Read back this checkpoint; does not launch a host, render, install or open audio."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import subprocess

root = Path.cwd()
out = Path(__file__).resolve().parent
fixes = out.parent
today = fixes.parent.parent


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load(path):
    return json.loads(path.read_text())


def build_input(name):
    # This checklist is Markdown, outside CMake source globs and CTest code.
    if name == "tests/host/logic-au.md":
        return False
    return name.startswith(("include/", "src/", "adapters/", "tests/", "tools/",
                            "cmake/", "third_party/")) or name in (
                                "CMakeLists.txt", "CMakePresets.json")


current = load(out / "source-manifest.json")
for name, digest in current.items():
    assert sha(root / name) == digest, name
verified = load(fixes / "full-matrix/source-manifest.json")
drift = [n for n in sorted(current.keys() | verified.keys())
         if build_input(n) and current.get(n) != verified.get(n)]
assert not drift, drift
matrix = load(fixes / "full-matrix/verification.json")
assert matrix["exitCode"] == 0 and len(matrix["completedPresets"]) == 4
assert not matrix["sourceDrift"]
for line in (fixes / "full-matrix/commands.jsonl").read_text().splitlines():
    record = json.loads(line)
    log = fixes / "full-matrix" / record["log"]
    assert record["exitCode"] == 0 and sha(log) == record["logSha256"]
    if record["label"].endswith("-test"):
        assert "100% tests passed, 0 tests failed out of 26" in log.read_text()

# Root CMake gates adapters/juce with BESSEL_BUILD_DESKTOP. These are the only
# changed compiled files relative to the retained default-core matrix.
desktop_only_tests = {"tests/desktop/au_format_probe.cpp",
                      "tests/desktop/format_test.cpp",
                      "tests/desktop/juce_processor_test.cpp",
                      "cmake/BesselAuCompatibility.cmake"}
core_before = load(root / "outputs/validation/m4-2026-11-08/core-final-02/source-manifest.json")
core_drift = [n for n in sorted(current.keys() | core_before.keys())
              if build_input(n) and not n.startswith(("adapters/", "tests/host/"))
              and n not in desktop_only_tests and current.get(n) != core_before.get(n)]
assert not core_drift, core_drift

review = root / ".superpowers/m4/logic-host-diagnostic-02"
for name, identity in load(review / "identity.json").items():
    if name == "adapters/juce/CMakeLists.txt":
        assert sha(root / ".superpowers/m4/sandbox-safe-03/CMakeLists.before.txt") == identity["afterSha256"]
    else:
        assert sha(root / name) == identity["afterSha256"], name
assert (review / "review-report.md").is_file()
assert (root / ".superpowers/m4/sandbox-safe-03/review-report.md").is_file()
assert sha(root / "adapters/juce/BesselProcessor.cpp") == "30b2535cf13679e0934c6e09b5139ccb0486928ad67aef8be01fa7389bc3b6ab"

signature_checks = []
def verify_bundle(bundle, expected_executable):
    # Use the native plist reader, as in stage-desktop.py. This host's Homebrew
    # Python pyexpat cannot load against the system libexpat; no system repair.
    plist = subprocess.run(["/usr/bin/plutil", "-convert", "json", "-o", "-",
                            str(bundle / "Contents/Info.plist")],
                           capture_output=True, text=True, timeout=15, check=True)
    info = json.loads(plist.stdout)
    assert sha(bundle / "Contents/MacOS" / info["CFBundleExecutable"]) == expected_executable
    command = ["/usr/bin/codesign", "--verify", "--deep", "--strict", str(bundle)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=15)
    signature_checks.append({"argv": command, "exitCode": result.returncode,
                             "stdout": result.stdout, "stderr": result.stderr})
    assert result.returncode == 0, result.stderr

for preset in matrix["completedPresets"]:
    stage = load(fixes / "full-matrix" / f"{preset}-stage-report.json")
    for bundle in stage["bundles"].values():
        verify_bundle(Path(bundle["path"]), bundle["stagedExecutableSha256"])
au_probes = load(fixes / "au-format-matrix.json")
assert len(au_probes) == 4 and all(p["exitCode"] == 0 for p in au_probes)
receipt = load(fixes / "update-installation-receipt.json")
target = Path(receipt["target"])
installed = {str(p.relative_to(target)): sha(p) for p in target.rglob("*") if p.is_file()}
assert installed == receipt["installedFiles"]
verify_bundle(target, receipt["stageIdentity"]["stagedExecutableSha256"])
assert any(c["argv"][0] == "/usr/bin/auval" and c["exitCode"] == 0
           and "AU VALIDATION SUCCEEDED." in c["stdout"] for c in receipt["commands"])

host_records = [json.loads(line) for line in
                (today / "logic-session-01/commands.jsonl").read_text().splitlines()]
for record in host_records:
    assert sha(today / "logic-session-01" / record["log"]) == record["logSha256"]
assert host_records[0]["label"] == "logic-unity-48k-compare" and host_records[0]["exitCode"] == 0
assert host_records[1]["label"] == "logic-half-before-fix-48k-compare" and host_records[1]["exitCode"] == 1


expected_host = {
 "sandbox-safe-first-compare":0,"sandbox-safe-repeat-compare":1,
 "sandbox-safe-reopened-compare":0,"apple-au-first-compare":0,"apple-au-repeat-compare":1,
 "impulse-half-48k-compare":1,"impulse-half-reopened-48k-compare":0,
 "half-96k-compare":1,"half-native-import-reopened-96k-compare":0,
 "half-native-repeat-96k-compare":0,"impulse-half-reopened-96k-compare":0,
 "dual-A-half-unity-96k-compare":0,"dual-B-half-half-96k-compare":1,
 "dual-B-correct-slot-96k-compare":0,"dual-C-isolation-96k-compare":0,
 "dual-C-reopened-96k-compare":0,
}
for label, code in expected_host.items():
    matches=[r for r in host_records if r["label"]==label]
    assert len(matches)==1 and matches[0]["exitCode"]==code, label
    record=matches[0]
    assert record["expectedExitCode"]==0 and record["matchedExpectedExit"]==(code==0), label
    content=(today/"logic-session-01"/record["log"]).read_text()
    metrics=json.loads(next(line for line in content.splitlines() if line.startswith('{"schemaVersion"')))
    assert metrics["threshold"]==1e-6 and metrics["channels"]==2
    if code==0:assert metrics["maxAbsError"]==0 and metrics["passed"] is True,label
    else:assert metrics["maxAbsError"]>1e-6 and metrics["passed"] is False,label
fixtures=load(today/"host-ready/manifest.json")["files"]
for name,identity in fixtures.items():assert sha(today/"host-ready"/name)==identity["sha256"],name
quarter=load(today/"host-ready/dual-instance-reference-manifest.json")
assert sha(today/"host-ready"/quarter["file"])==quarter["sha256"]
apple=load(fixes.parent/"remote-host-04/apple-only-results.json")
assert [(r["mode"],r["lifecycle"],r["timestampFlags"],r["exitCode"]) for r in apple["results"]]==[
 ("local","reset","sample",0),("remote","reset","sample",1),
 ("remote","reinitialize","sample",0),("remote","reset","host",1)]
for r in apple["results"]:
    assert not r["timedOut"] and r["ownedProcessStopped"]
    log=(root/r["log"]).read_text()
    assert "INSTANCE loadedOutOfProcess="+("1" if r["mode"]=="remote" else "0") in log
    assert ("actual=0.25" in log)==(r["exitCode"]==0)

evidence = {}
for directory in (fixes / "full-matrix", today / "logic-session-01", today / "host-ready", review, fixes.parent / "remote-host-04",
                  root / ".superpowers/m4/sandbox-safe-03"):
    for path in sorted(directory.rglob("*")):
        if path.is_file():
            evidence[str(path.relative_to(root))] = sha(path)
for path in sorted(fixes.parent.iterdir()):
    if path.is_file():
        evidence[str(path.relative_to(root))] = sha(path)
for path in sorted(fixes.iterdir()):
    if path.is_file():evidence[str(path.relative_to(root))]=sha(path)
status = {"recordedAt": datetime.now(timezone.utc).isoformat(), "readback": "PASS",
          "desktopPresets": 4, "ctestGroupsPerPreset": 26, "buildInputDrift": drift,
          "coreRelevantInputDrift": core_drift, "signedBundlesReadBack": len(signature_checks),
          "auProbePresetsPassed": 4, "installedAuMatchesUpdatedReceipt": True,
          "originalLogicUnity": "PASS maxAbsError0", "originalLogicHalf": "FAIL retained",
          "cleanLogicExactHalf": "PASS first and reopen maxAbsError0; repeat48 FAIL first1024zero",
          "noPluginControls": "PASS twice maxAbsError0",
          "forcedRemoteMode": "FAIL retained; atomic inputPulls13 unchanged at same-time mode switch",
          "candidateInstalled": True,
          "updatedLogicHalfAndReopen": "PASS first48 and reopen48; repeat48 FAIL retained",
          "logic96Constant": "PASS first and repeat maxAbsError0",
          "logicImpulse48And96Reopened": "PASS maxAbsError0",
          "logicDualABCAndReopen": "PASS maxAbsError0; wrong-target B failure retained",
          "appleAuLogicControl": "PASS first; FAIL repeated first1024zero",
          "logicCleanup": "normal exit confirmed by CUA inventory",
          "fullM4": "PENDING", "githubSnapshotIncludesTheseChanges": False,
          "signatureChecks": signature_checks, "evidenceHashes": evidence}
(out / "verified-status.json").write_text(json.dumps(status, indent=2) + "\n")
print(json.dumps({k: v for k, v in status.items() if k not in ("signatureChecks", "evidenceHashes")}))
