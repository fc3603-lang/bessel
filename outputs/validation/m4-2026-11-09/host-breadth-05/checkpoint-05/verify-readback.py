"""Read existing evidence and current package. No host launch, render or installation."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import struct
import subprocess

root = Path.cwd()
out = Path(__file__).resolve().parent
batch = out.parent
today = batch.parent


def load(path):
    return json.loads(path.read_text())


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_input(name):
    # Exact Markdown checklist exclusion; no compiled input is excluded here.
    return name != "tests/host/logic-au.md" and (
        name.startswith(("include/", "src/", "adapters/", "tests/", "tools/", "cmake/", "third_party/"))
        or name in ("CMakeLists.txt", "CMakePresets.json"))


current = load(out / "source-manifest.json")
for name, digest in current.items():
    assert sha(root / name) == digest, name
built = load(batch / "full-matrix/source-manifest.json")
drift = [n for n in sorted(current.keys() | built.keys())
         if build_input(n) and current.get(n) != built.get(n)]
assert not drift, drift
matrix = load(batch / "full-matrix/verification.json")
assert matrix["exitCode"] == 0 and len(matrix["completedPresets"]) == 4
assert matrix["sourceDrift"] == []
for line in (batch / "full-matrix/commands.jsonl").read_text().splitlines():
    rec = json.loads(line)
    log = batch / "full-matrix" / rec["log"]
    assert rec["exitCode"] == 0 and sha(log) == rec["logSha256"]
    if rec["label"].endswith("-test"):
        assert "100% tests passed, 0 tests failed out of 26" in log.read_text()

# Retained default-core evidence applies only to unchanged core-relevant inputs.
desktop_only = {"tests/desktop/au_format_probe.cpp", "tests/desktop/format_test.cpp",
                "tests/desktop/juce_processor_test.cpp", "cmake/BesselAuCompatibility.cmake"}
core = load(root / "outputs/validation/m4-2026-11-08/core-final-02/source-manifest.json")
core_drift = [n for n in sorted(current.keys() | core.keys())
              if build_input(n) and not n.startswith(("adapters/", "tests/host/"))
              and n not in desktop_only and current.get(n) != core.get(n)]
assert not core_drift, core_drift
assert sha(root / "adapters/juce/BesselProcessor.cpp") == "30b2535cf13679e0934c6e09b5139ccb0486928ad67aef8be01fa7389bc3b6ab"
assert sha(root / "cmake/BesselAuCompatibility.cmake") == "4e0d4cbcfa0950d0a07eca976a94b0236bb94fd3a8df0d16dc8723a39f57fcde"
assert sha(root / "tests/desktop/au_format_probe.cpp") == "b2b2f7097a31a4446b18e15defb3cdc110a740e8b6d7cce3308c6c50b300b1b9"
assert (root / ".superpowers/m4/au-layout-05-review.md").is_file()

signatures = []


def verify_bundle(bundle, digest):
    plist = subprocess.run(["/usr/bin/plutil", "-convert", "json", "-o", "-",
                            str(bundle / "Contents/Info.plist")], capture_output=True, text=True,
                           check=True, timeout=10)
    info = json.loads(plist.stdout)
    assert sha(bundle / "Contents/MacOS" / info["CFBundleExecutable"]) == digest
    command = ["/usr/bin/codesign", "--verify", "--deep", "--strict", str(bundle)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=15)
    signatures.append({"command": command, "exitCode": result.returncode,
                       "stdout": result.stdout, "stderr": result.stderr})
    assert result.returncode == 0, result.stderr


for preset in matrix["completedPresets"]:
    for bundle in load(batch / f"full-matrix/{preset}-stage-report.json")["bundles"].values():
        verify_bundle(Path(bundle["path"]), bundle["stagedExecutableSha256"])
probes = load(batch / "au-format-matrix.json")
assert len(probes) == 4
for probe in probes:
    assert probe["exitCode"] == 0 and probe["probe"]["ownedProcessStopped"]
    assert sha(root / probe["log"]) == probe["logSha256"]
    assert sha(Path(probe["command"][-1]) / "Contents/MacOS/BESSEL Development") == probe["executableSha256"]
receipt = load(batch / "update-installation-receipt.json")
target = Path(receipt["target"])
assert receipt["updated"] and receipt["exitCode"] == 0
assert {str(p.relative_to(target)): sha(p) for p in target.rglob("*") if p.is_file()} == receipt["installedFiles"]
verify_bundle(target, receipt["stageIdentity"]["stagedExecutableSha256"])
assert any(c["argv"][0] == "/usr/bin/auval" and c["exitCode"] == 0
           and "AU VALIDATION SUCCEEDED." in c["stdout"] for c in receipt["commands"])

records = load(batch / "results.json")["records"]
for rec in records:
    assert sha(batch / rec["log"]) == rec["logSha256"]
expected = {"logic-mono-unity-compare": 0, "logic-mono-double-first-compare": 0,
            "logic-mono-double-reopened-compare": 0, "logic-automation-disabled-zero-compare": 0,
            "logic-automation-read-double-compare": 1, "logic-automation-zero-to-two-ramp-compare": 0,
            "logic-automation-disabled-double-compare": 0, "logic-automation-two-to-zero-ramp-compare": 0,
            "logic-automation-zero-reopened-compare": 0}
for label, code in expected.items():
    matches = [r for r in records if r["label"] == label]
    assert len(matches) == 1, label
    rec = matches[0]
    assert rec["exitCode"] == code and rec["expectedExitCode"] == 0
    metrics = json.loads(next(x for x in (batch / rec["log"]).read_text().splitlines()
                              if x.startswith('{"schemaVersion"')))
    assert metrics["threshold"] == 1e-6 and metrics["frames"] == 96000 and metrics["channels"] == 2
    assert metrics["passed"] == (code == 0)
    if code == 0:
        assert metrics["maxAbsError"] == 0
    else:
        assert metrics["maxAbsError"] == .4921875
for name, identity in load(batch / "actual-wave-identity.json")["files"].items():
    assert sha(today / "logic-session-01" / name) == identity["sha256"], name

manifest = load(batch / "fixture-manifest.json")
assert len(manifest["files"]) == 10
for name, identity in manifest["files"].items():
    path = batch / name
    assert sha(path) == identity["sha256"], name
    raw = path.read_bytes()
    assert raw[:4] == b"RIFF" and raw[8:12] == b"WAVE"
    chunks = {}
    pos = 12
    while pos + 8 <= len(raw):
        tag, count = struct.unpack_from("<4sI", raw, pos)
        chunks[tag] = raw[pos+8:pos+8+count]
        pos += 8 + count + (count % 2)
    fmt, channels, rate, _, align, bits = struct.unpack("<HHIIHH", chunks[b"fmt "])
    assert (fmt, channels, rate, align, bits) == (3, identity["channels"], 96000, channels*4, 32)
    data = chunks[b"data"]
    assert len(data) == 96000 * channels * 4
    for frame in range(96000):
        if name == "mono-96000-input.wav": values = (.25,)
        elif name == "mono-centre-0dB-unity-reference.wav": values = (.25, .25)
        elif name == "gain-two-reference.wav": values = (.5, .5)
        elif name == "gain-zero-reference.wav": values = (0., 0.)
        elif name == "automation-zero-to-two-64-reference.wav": values = (min(frame+1,64)/128.,)*2
        elif name == "automation-two-to-zero-64-reference.wav": values = (.5-min(frame+1,64)/128.,)*2
        elif name == "aux-96000-input.wav": values = (.0625, -.125)
        elif name == "aux-mix-reference.wav": values = (.4375, .625)
        elif name == "latency-128-raw-reference.wav": values = (.5 if frame == 128 else 0., -.25 if frame == 129 else 0.)
        elif name == "latency-compensated-two-track-reference.wav": values = (1. if frame == 0 else 0., -.5 if frame == 1 else 0.)
        else: raise AssertionError(name)
        assert struct.unpack_from("<"+"f"*channels, data, frame*channels*4) == values, (name, frame)

status = {"recordedAt": datetime.now(timezone.utc).isoformat(), "readback": "PASS",
          "buildInputDrift": drift, "coreRelevantInputDrift": core_drift,
          "desktopPresets": 4, "ctestGroupsPerPreset": 26, "nativeAuPresets": 4,
          "signedBundlesReadBack": len(signatures), "installedAuMatchesReceipt": True,
          "monoLogicExportsPassed": 3, "boundedAutomationLogicExportsPassed": 5,
          "originalWrongAutomationReferenceFailureRetained": True,
          "independentFixtureFilesEverySampleReadBack": 10,
          "auxLogic": "PENDING user sidechain selection and actual audio",
          "logicNonzeroCompensation": "PENDING", "repeat48Compatibility": "FAIL retained",
          "fullM4": "PENDING", "githubSynced": False, "signatures": signatures}
(out / "verified-status.json").write_text(json.dumps(status, indent=2) + "\n")
print(json.dumps({k:v for k,v in status.items() if k != "signatures"}))
