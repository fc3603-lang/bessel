"""Exercise the asset-rendering CLI against literal WAV samples; no device."""
from pathlib import Path
import json
import math
import os
import struct
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1])


def wav(path, samples, rate=48000):
    data = struct.pack('<' + 'f' * len(samples), *samples)
    path.write_bytes(b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' +
                     struct.pack('<IHHIIHH', 16, 3, 1, rate, rate * 4, 4, 32) +
                     b'data' + struct.pack('<I', len(data)) + data)


with tempfile.TemporaryDirectory(prefix='bessel-model-cli-') as folder:
    root = Path(folder)
    inp, ir = root / 'input.wav', root / 'cab.wav'
    wav(inp, [.25] + [0.] * 256)
    wav(ir, [.5, .25])
    base = [str(exe), '--amp', '-', '--ir', str(ir), '--input', str(inp)]
    out, report = root / 'output.wav', root / 'report.json'
    result = subprocess.run(base + ['--output', str(out), '--report', str(report), '--block-size', '31'],
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
    info = json.loads(report.read_text())
    assert info['frames'] == 257 and info['channels'] == 1 and info['sampleRate'] == 48000
    assert info['latencyFrames'] == 0 and info['tailFrames'] == 1
    data = out.read_bytes()
    offset = data.index(b'data')
    size = struct.unpack_from('<I', data, offset + 4)[0]
    actual = struct.unpack_from('<' + 'f' * (size // 4), data, offset + 8)
    # The IR [0.5, 0.25] is played at unit energy: divided by sqrt(0.3125).
    gain = 1 / math.sqrt(.3125)
    expected = (.25 * .5 * gain, .25 * .25 * gain) + (0.,) * 255
    assert len(actual) == len(expected) and all(math.isclose(a, e, rel_tol=1e-6, abs_tol=1e-9)
                                                for a, e in zip(actual, expected)), actual[:5]
    prior = out.read_bytes()
    result = subprocess.run(base + ['--output', str(out), '--report', str(root / 'new.json')], capture_output=True)
    assert result.returncode != 0 and out.read_bytes() == prior
    # An IR at another rate is converted and renders; an unreadable one
    # fails and leaves no output.
    wav(ir, [.5], rate=44100)
    result = subprocess.run(base + ['--output', str(root / 'rate.wav'), '--report', str(root / 'rate.json')], capture_output=True)
    assert result.returncode == 0 and (root / 'rate.wav').exists(), result.stderr
    ir.write_bytes(b'not a wave file')
    result = subprocess.run(base + ['--output', str(root / 'bad.wav'), '--report', str(root / 'bad.json')], capture_output=True)
    assert result.returncode != 0 and not (root / 'bad.wav').exists()
    result = subprocess.run(base + ['--output', str(root / 'zero.wav'), '--report', str(root / 'zero.json'), '--block-size', '0'], capture_output=True)
    assert result.returncode != 0 and not (root / 'zero.wav').exists()
    if hasattr(os, 'mkfifo'):
        # Opening the FIFO writer proves the renderer has passed its initial
        # exists() check and started reading. Publish the competing file then.
        wav(ir, [.5, .25])
        for competing in ('output', 'report'):
            fifo = root / ('input-' + competing + '.fifo')
            os.mkfifo(fifo)
            raceOut, raceReport = root / ('race-' + competing + '.wav'), root / ('race-' + competing + '.json')
            command = [str(exe), '--amp', '-', '--ir', str(ir), '--input', str(fifo),
                       '--output', str(raceOut), '--report', str(raceReport)]
            process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            with fifo.open('wb') as writer:
                protected = raceOut if competing == 'output' else raceReport
                protected.write_bytes(b'concurrently-created-user-data')
                writer.write(inp.read_bytes())
            stdout, stderr = process.communicate(timeout=30)
            assert process.returncode != 0, (stdout, stderr)
            assert protected.read_bytes() == b'concurrently-created-user-data'
print('PASS asset-render CLI: literal convolution, report, no clobber, wrong rate, invalid block')
