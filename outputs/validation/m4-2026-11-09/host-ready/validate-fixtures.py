import hashlib
import json
from pathlib import Path
import struct
import subprocess

out = Path(__file__).resolve().parent
root = out.parents[3]
manifest = json.loads((out / "manifest.json").read_text())
for name, item in manifest["files"].items():
    data = (out / name).read_bytes()
    assert hashlib.sha256(data).hexdigest() == item["sha256"]
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    assert struct.unpack_from("<I", data, 4)[0] == len(data) - 8
    assert data[12:16] == b"fmt " and data[36:40] == b"data"
    encoding, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", data, 20)
    assert (encoding, channels, rate, bits) == (3, 2, item["sampleRate"], 32)
    samples = struct.unpack_from("<" + "f" * (item["frames"] * 2), data, 44)
    if item["signal"] == "constant":
        assert all(value == .25 * item["gain"] for value in samples)
    else:
        assert samples[0] == .5 * item["gain"]
        assert samples[3] == -.25 * item["gain"]
        assert all(value == 0 for i, value in enumerate(samples) if i not in (0, 3))

commands = []
for rate in (48000, 96000):
    for signal in ("constant", "impulse"):
        for gain, expected_exit in (("unity", 0), ("half", 1)):
            command = [str(root / "build/desktop-macos-release/bin/bessel_render"), "compare",
                       "--actual", str(out / f"{signal}-{rate}-input.wav"), "--reference",
                       str(out / f"{signal}-{rate}-{gain}-reference.wav"), "--max-error", "0.000001"]
            result = subprocess.run(command, capture_output=True, text=True, timeout=10)
            assert result.returncode == expected_exit, result.stderr
            metrics = json.loads(result.stdout)
            expected_error = 0 if gain == "unity" else (.125 if signal == "constant" else .25)
            assert metrics["maxAbsError"] == expected_error
            commands.append({"argv": command, "exitCode": result.returncode,
                             "expectedExitCode": expected_exit, "metrics": metrics})
(out / "fixture-readback.json").write_text(json.dumps({"result": "PASS", "files": 12,
                                                     "commands": commands}, indent=2) + "\n")
print("PASS 12 WAV hashes/metadata/actual samples; CLI comparison 4 positive + 4 negative cases")
