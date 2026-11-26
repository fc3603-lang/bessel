"""True user asset chain vs pristine NAM and independent direct convolution."""
from pathlib import Path
import hashlib
import json
import math
import struct
import subprocess
import sys
import tempfile

renderer, nam_ref, cab_ref, probe, model, ir = map(Path, sys.argv[1:])
assert hashlib.sha256(model.read_bytes()).hexdigest() == '2d2d744516dc0197737a2c5001010429692d4cb20d72b08264781de626fcf4ca'
assert hashlib.sha256(ir.read_bytes()).hexdigest() == '50656f74a3f67aed28ff01912d0eb8bb66f3b8b769f7b56f6fbce04dd2096182'


def write(path, values):
    raw = struct.pack('<' + 'f' * len(values), *values)
    path.write_bytes(b'RIFF' + struct.pack('<I', 36 + len(raw)) + b'WAVEfmt ' +
                     struct.pack('<IHHIIHH', 16, 3, 1, 48000, 192000, 4, 32) + b'data' +
                     struct.pack('<I', len(raw)) + raw)


def read(path):
    raw = path.read_bytes()
    at = raw.index(b'data')
    count = struct.unpack_from('<I', raw, at + 4)[0] // 4
    return struct.unpack_from('<' + 'f' * count, raw, at + 8)


def run(*args):
    result = subprocess.run(list(map(str, args)), capture_output=True, text=True, timeout=240)
    assert result.returncode == 0, (args, result.stdout, result.stderr)
    return result.stdout


def compare(actual, expected):
    assert len(actual) == len(expected) == 1025
    assert all(math.isfinite(value) for value in (*actual, *expected))
    error = max(abs(x - y) for x, y in zip(actual, expected))
    assert error <= 1e-5, error
    return error


with tempfile.TemporaryDirectory(prefix='bessel-user-chain-') as directory:
    d = Path(directory)
    values = [struct.unpack('<f', struct.pack('<f', .05 * math.sin(n * .071) + .01 * math.sin(n * .193)))[0]
              for n in range(1025)]
    write(d / 'input.wav', values)
    write(d / 'half.wav', [v * .5 for v in values])
    for label, source in [('a', 'input.wav'), ('b', 'half.wav')]:
        run(nam_ref, model, d / source, d / (label + '-amp.wav'), '128')
        run(cab_ref, d / (label + '-amp.wav'), ir, d / (label + '-reference.wav'))
    run(renderer, '--amp', model, '--ir', ir, '--input', d / 'input.wav',
        '--output', d / 'actual.wav', '--report', d / 'actual.json', '--block-size', '31')
    report = json.loads((d / 'actual.json').read_text())
    assert report['ampModuleType'] == 'amp.nam.wavenet' and report['quality'] == 'full'
    assert report['latencyFrames'] == 0 and report['tailFrames'] == 9055
    one, a, b = read(d / 'actual.wav'), read(d / 'a-reference.wav'), read(d / 'b-reference.wav')
    one_error = compare(one, a)
    assert max(abs(v) for v in one) > .001
    state = d / 'saved.daw'
    result = json.loads(run(probe, model, ir, d / 'input.wav', d / 'dual.wav', d / 'reopened.wav', state))
    assert result['allocations'] == result['frees'] == 0 and result['rejected_preserved']
    state_bytes = state.read_bytes()
    # The producing process has exited before a new process reads the saved
    # native DAW state; no in-memory payload or DSP history can be reused.
    fresh = json.loads(run(probe, '--restore', state, d / 'input.wav', d / 'fresh-process.wav'))
    assert fresh['crossProcessRestored'] and fresh['frames'] == len(values)
    assert fresh['processId'] != result['processId']
    assert fresh['stateSha256'] == hashlib.sha256(state_bytes).hexdigest()
    assert fresh['allocations'] == fresh['frees'] == 0
    assert state.read_bytes() == state_bytes
    expected = [struct.unpack('<f', struct.pack('<f', x + y))[0] for x, y in zip(a, b)]
    errors = [compare(read(d / name), expected)
              for name in ('dual.wav', 'reopened.wav', 'fresh-process.wav')]
    # A second producer must not replace persisted state, and restoration must
    # not replace an existing audio output.
    failed = subprocess.run(list(map(str, [probe, model, ir, d / 'input.wav',
        d / 'unused.wav', d / 'unused-reopened.wav', state])), capture_output=True, text=True, timeout=240)
    assert failed.returncode != 0 and state.read_bytes() == state_bytes
    assert not (d / 'unused.wav').exists() and not (d / 'unused-reopened.wav').exists()
    protected = d / 'protected.wav'
    protected.write_bytes(b'KEEP EXISTING OUTPUT')
    failed = subprocess.run(list(map(str, [probe, '--restore', state, d / 'input.wav', protected])),
                            capture_output=True, text=True, timeout=240)
    assert failed.returncode != 0 and protected.read_bytes() == b'KEEP EXISTING OUTPUT'
    print(json.dumps({'singleMaxAbsError': one_error, 'dualMaxAbsError': errors[0],
                      'reopenedMaxAbsError': errors[1], 'rejectedPreserved': True,
                      'freshProcessMaxAbsError': errors[2], 'stateSha256': hashlib.sha256(state_bytes).hexdigest(),
                      'crossProcessRestored': True, 'stateAndOutputNonoverwrite': True,
                      'audioAllocations': 0, 'audioDeallocations': 0, 'threshold': 1e-5}))
