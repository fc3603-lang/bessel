import hashlib
import json
from pathlib import Path
import subprocess

root = Path.cwd()
out = Path(__file__).resolve().parent
today = out.parent
current = json.loads((out / "source-manifest.json").read_text())
verified = json.loads((today / "format-final/source-manifest.json").read_text())
def build_input(name):
    return name.startswith(("include/", "src/", "adapters/", "tests/", "tools/", "cmake/", "third_party/")) or name in ("CMakeLists.txt", "CMakePresets.json")
drift = [name for name in sorted(current.keys() | verified.keys())
         if build_input(name) and current.get(name) != verified.get(name)]
assert not drift, drift
for name, digest in current.items():
    assert hashlib.sha256((root / name).read_bytes()).hexdigest() == digest, name
matrix = json.loads((today / "format-final/verification.json").read_text())
assert matrix["exitCode"] == 0 and len(matrix["completedPresets"]) == 4 and not matrix["sourceDrift"]
receipt = json.loads((today / "host-ready/installation-receipt.json").read_text())
target = Path(receipt["target"])
installed = {str(p.relative_to(target)): hashlib.sha256(p.read_bytes()).hexdigest()
             for p in target.rglob("*") if p.is_file()}
assert installed == receipt["installedFiles"] == receipt["sourceFiles"]
sign = subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(target)],
                      capture_output=True, text=True, timeout=15)
assert sign.returncode == 0, sign.stderr
strict = json.loads((today / "host-ready/auval-installed-strict.json").read_text())
assert strict["exitCode"] == 0 and not strict["timedOut"]
assert "AU VALIDATION SUCCEEDED." in (today / "host-ready/auval-installed-strict.log").read_text()
fixtures = json.loads((today / "host-ready/fixture-readback.json").read_text())
assert fixtures["result"] == "PASS" and fixtures["files"] == 12
core = root / "outputs/validation/m4-2026-11-08/core-final-02/source-manifest.json"
core_verified = json.loads(core.read_text())
def core_input(name):
    return build_input(name) and not name.startswith(("adapters/", "tests/host/")) and name not in (
        "tests/desktop/au_format_probe.cpp", "tests/desktop/format_test.cpp")
core_drift = [name for name in sorted(current.keys() | core_verified.keys())
              if core_input(name) and current.get(name) != core_verified.get(name)]
assert not core_drift, core_drift
evidence = {}
for directory in (today / "format-final", today / "host-ready", today / "format-expanded"):
    for p in sorted(directory.rglob("*")):
        if p.is_file():
            evidence[str(p.relative_to(root))] = hashlib.sha256(p.read_bytes()).hexdigest()
p = today / "standalone-ui-release.md"
evidence[str(p.relative_to(root))] = hashlib.sha256(p.read_bytes()).hexdigest()
result = {"result": "PASS", "desktopPresetsPassed": 4, "desktopCtestGroupsPerPreset": 26,
          "nativeVst3CasesPerPreset": 3, "currentBuildInputDrift": drift,
          "unchangedCoreRelevantInputDrift": core_drift, "installedAuSignatureVerified": True,
          "installedAuContentMatchesReceipt": True, "strictAuvalExitCode": 0,
          "fixtureFiles": 12, "evidenceHashes": evidence,
          "notValidated": ["actual Logic/Cubase projects", "physical device streaming"],
          "LogicLaunchApproval": "requested; no answer at this checkpoint"}
(out / "verified-status.json").write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({k: v for k, v in result.items() if k != "evidenceHashes"}))
