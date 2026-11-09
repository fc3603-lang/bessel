"""Independent literal float32 host fixtures, with byte and every-sample readback."""
from pathlib import Path
import hashlib
import json
import math
import struct
import subprocess

OUT = Path(__file__).resolve().parent
ROOT = OUT.parents[3]
RATE = 96000


def wave(channels, sample):
    payload = b"".join(struct.pack("<f", sample(f, c))
                       for f in range(RATE) for c in range(channels))
    fmt = struct.pack("<HHIIHH", 3, channels, RATE, RATE * channels * 4, channels * 4, 32)
    return b"RIFF" + struct.pack("<I", 36 + len(payload)) + b"WAVEfmt " + struct.pack("<I", 16) + fmt + b"data" + struct.pack("<I", len(payload)) + payload


cases = {
    "mono-96000-input.wav": (1, lambda f, c: .25, "mono input .25"),
    "mono-centre-0dB-unity-reference.wav": (2, lambda f, c: .25, "mono unity, explicitly 0 dB project pan law"),
    "gain-two-reference.wav": (2, lambda f, c: .5, ".25 * 2; restored state or settled automation"),
    "gain-zero-reference.wav": (2, lambda f, c: 0, ".25 * 0"),
    # Existing Gain contract: block-boundary event, 64-frame linear smoothing,
    # first increment before the first output sample. No actual WAV is read.
    "automation-zero-to-two-64-reference.wav": (2, lambda f, c: min(f + 1, 64) / 128, ".25 input, gain 0 -> 2 over exactly 64 frames"),
    "automation-two-to-zero-64-reference.wav": (2, lambda f, c: .5 - min(f + 1, 64) / 128, ".25 input, gain 2 -> 0 over exactly 64 frames"),
    "aux-96000-input.wav": (2, lambda f, c: (.0625, -.125)[c], "stereo aux distinguishable from main"),
    "aux-mix-reference.wav": (2, lambda f, c: (.4375, .625)[c], "literal reference: 2 * (.25,.25) - (.0625,-.125)"),
    "latency-128-raw-reference.wav": (2, lambda f, c: (.5, -.25)[c] if f == 128 + c else 0, "raw 128-frame delayed impulse, no host compensation"),
    "latency-compensated-two-track-reference.wav": (2, lambda f, c: (1, -.5)[c] if f == c else 0, "two aligned unity copies of the original impulse"),
}
manifest = {"sampleRate": RATE, "frames": RATE, "encoding": "IEEE float32 little endian",
            "derivation": "Python struct and fixed literals; no BESSEL DSP/renderer generates expected samples",
            "files": {}}
for name, (channels, expected, meaning) in cases.items():
    path = OUT / name
    data = wave(channels, expected)
    if path.exists():
        assert path.read_bytes() == data, f"refuse changed existing fixture: {name}"
    else:
        path.write_bytes(data)
    readback = path.read_bytes()
    assert readback[:4] == b"RIFF" and readback[8:16] == b"WAVEfmt "
    assert struct.unpack_from("<I", readback, 4)[0] == len(readback) - 8
    assert struct.unpack_from("<HHIIHH", readback, 20) == (3, channels, RATE, RATE * channels * 4, channels * 4, 32)
    samples = struct.unpack_from("<" + "f" * (RATE * channels), readback, 44)
    assert all(math.isfinite(value) and value == expected(i // channels, i % channels)
               for i, value in enumerate(samples))
    manifest["files"][name] = {"sha256": hashlib.sha256(readback).hexdigest(),
                               "bytes": len(readback), "channels": channels, "meaning": meaning}

renderer = ROOT / "build/desktop-macos-release/bin/bessel_render"
comparisons = []
for actual, reference, exit_code, error in (
    ("gain-two-reference.wav", "gain-two-reference.wav", 0, 0),
    ("gain-zero-reference.wav", "gain-two-reference.wav", 1, .5),
    ("aux-mix-reference.wav", "mono-centre-0dB-unity-reference.wav", 1, .375),
    ("latency-128-raw-reference.wav", "latency-compensated-two-track-reference.wav", 1, 1),
):
    command = [str(renderer), "compare", "--actual", str(OUT / actual),
               "--reference", str(OUT / reference), "--max-error", "0.000001"]
    result = subprocess.run(command, capture_output=True, text=True, timeout=10)
    metrics = json.loads(result.stdout)
    assert result.returncode == exit_code and metrics["maxAbsError"] == error, result.stdout + result.stderr
    comparisons.append({"command": command, "exitCode": result.returncode,
                        "expectedExitCode": exit_code, "metrics": metrics})
manifest["negativeControlScope"] = "These intentional comparison failures check fixture discrimination; actual Logic acceptance always expects exit 0."
manifest["comparisons"] = comparisons
(OUT / "fixture-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
print("PASS 10 independent 96k fixtures: hashes, metadata, every sample; compare 1 positive + 3 negative controls")
