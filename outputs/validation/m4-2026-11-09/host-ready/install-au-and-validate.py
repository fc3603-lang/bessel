"""One authorized first installation, followed by isolated auval validation."""
import ctypes
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(__file__).resolve().parent
manifest = json.loads((OUT / "manifest.json").read_text())
source = Path(manifest["bundle"]["path"])
target = Path(manifest["installTarget"])
receipt = {"startedAt": datetime.now(timezone.utc).isoformat(),
           "authorization": "2026-11-09 user: 允许新装 AU 并运行 auval",
           "source": str(source), "target": str(target), "installed": False,
           "scope": "first AU installation + auval only; no Logic/device launch", "commands": []}


def files(directory):
    result = {}
    for path in sorted(directory.rglob("*")):
        if path.is_symlink():
            raise RuntimeError("unexpected bundle symlink")
        if path.is_file():
            result[str(path.relative_to(directory))] = hashlib.sha256(path.read_bytes()).hexdigest()
    return result


def run(command):
    result = subprocess.run(command, capture_output=True, text=True, timeout=30)
    receipt["commands"].append({"argv": command, "exitCode": result.returncode,
                                "stdout": result.stdout, "stderr": result.stderr})
    result.check_returncode()
    return result.stdout


try:
    if target.exists() or target.is_symlink():
        raise RuntimeError("refuse an existing installation; read it back before any next action")
    run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(source)])
    expected = files(source)
    if expected["Contents/MacOS/BESSEL Development"] != manifest["bundle"]["stagedExecutableSha256"]:
        raise RuntimeError("source differs from the reviewed Release binary")
    receipt["sourceFiles"] = expected
    with tempfile.TemporaryDirectory(prefix=".bessel-first-install-", dir=target.parent) as scratch:
        prepared = Path(scratch) / target.name
        for path in [source, *sorted(source.rglob("*"))]:
            dest = prepared / path.relative_to(source)
            if path.is_dir():
                dest.mkdir(parents=True, exist_ok=True)
            elif path.is_file():
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, dest)
                dest.chmod(stat.S_IMODE(path.stat().st_mode))
        if files(prepared) != expected:
            raise RuntimeError("prepared bundle differs from source")
        run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(prepared)])
        # Atomic no-overwrite publication, including concurrent target creation.
        libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib", use_errno=True)
        rename = libc.renamex_np
        rename.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint]
        rename.restype = ctypes.c_int
        if rename(os.fsencode(prepared), os.fsencode(target), 0x00000004):
            code = ctypes.get_errno()
            raise OSError(code, os.strerror(code))
        receipt["installed"] = True
    receipt["installedFiles"] = files(target)
    if receipt["installedFiles"] != expected:
        raise RuntimeError("installed readback differs from source")
    run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(target)])
    run(["/usr/bin/lipo", "-archs", str(target / "Contents/MacOS/BESSEL Development")])
    receipt["installedInfo"] = json.loads(run(["/usr/bin/plutil", "-convert", "json", "-o", "-",
                                               str(target / "Contents/Info.plist")]))
    command = ["/usr/bin/auval", "-v", "aufx", "Bssl", "Hnkl"]
    print("Installed new AU; exact file and signature readback passed. Running auval.", flush=True)
    with (OUT / "auval-first-install.log").open("w") as log:
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        receipt["auvalPid"] = process.pid
        receipt["auvalCommand"] = command
        try:
            code = process.wait(timeout=90)
            receipt["auvalTimedOut"] = False
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGTERM)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
            code = 124
            receipt["auvalTimedOut"] = True
        receipt.update(auvalExitCode=code, ownedAuvalStopped=process.poll() is not None,
                       exitCode=code)
except Exception as error:
    receipt.update(exitCode=1, error=str(error))
finally:
    receipt["finishedAt"] = datetime.now(timezone.utc).isoformat()
    (OUT / "installation-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
print(json.dumps({key: receipt.get(key) for key in
                  ["installed", "exitCode", "auvalExitCode", "auvalTimedOut", "error"]}))
sys.exit(receipt["exitCode"])
