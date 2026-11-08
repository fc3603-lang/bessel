#!/usr/bin/env python3
"""Black-box offline tests. WAV fixtures are independently encoded with struct."""
import json, math, os, pathlib, stat, struct, subprocess, sys, tempfile, unittest
BIN = str(pathlib.Path(sys.argv[1]).resolve())
ROOT = pathlib.Path(sys.argv[2])
sys.argv[1:] = []

class Tools(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.p = pathlib.Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def runcli(self, *args, ok=True):
        r = subprocess.run([BIN, *map(str, args)], text=True, capture_output=True)
        self.assertEqual(r.returncode == 0, ok, (r.returncode, r.stdout, r.stderr, args))
        if not ok:
            self.assertTrue(r.stderr.strip())
        return r

    def wav(self, name, values, ch=1, sr=48000, pcm=False, extra=False):
        data = struct.pack('<' + ('h' if pcm else 'f') * len(values),
            *([int(x * 32768) for x in values] if pcm else values))
        fmt = struct.pack('<HHIIHH',
            1 if pcm else 3,
            ch,
            sr,
            sr * ch * (2 if pcm else 4),
            ch * (2 if pcm else 4),
            16 if pcm else 32)
        chunks = b'fmt ' + struct.pack('<I', len(fmt)) + fmt
        if extra:
            chunks += b'JUNK' + struct.pack('<I', 3) + b'abc\x00'
        chunks += b'data' + struct.pack('<I', len(data)) + data
        path = self.p / name
        path.write_bytes(b'RIFF' + struct.pack('<I', len(chunks) + 4) + b'WAVE' + chunks)
        return path

    def readwav(self, path):
        b = path.read_bytes()
        self.assertEqual(b[:4], b'RIFF')
        pos = 12
        fmt = None
        data = None
        while pos + 8 <= len(b):
            tag = b[pos:pos + 4]
            size = struct.unpack_from('<I', b, pos + 4)[0]
            chunk = b[pos + 8:pos + 8 + size]
            if tag == b'fmt ':
                fmt = struct.unpack_from('<HHIIHH', chunk)
            if tag == b'data':
                data = chunk
            pos += 8 + size + (size & 1)
        self.assertEqual(fmt[0], 3)
        return (fmt, struct.unpack('<' + 'f' * (len(data) // 4), data))

    def rig(self, text, name='a.rig'):
        p = self.p / name
        p.write_text('bessel-rig 1\n' + text)
        return p

    def render(self, rig, inp, **opts):
        out = self.p / 'out.wav'
        report = self.p / 'report.json'
        args = ['render', '--rig', rig, '--input', inp, '--output', out, '--report', report]
        for key, val in opts.items():
            args += ['--' + key.replace('_', '-')]
            if val is not True:
                args += [val]
        self.runcli(*args)
        return (self.readwav(out), json.loads(report.read_text()))

    def test_help_and_usage(self):
        self.assertIn('generate', self.runcli('help').stdout)
        for args in [[],
            ['unknown'],
            ['generate'],
            ['render'],
            ['compare'],
            ['generate',
            '--bogus',
            'x']]:
            self.runcli(*args, ok=False)

    def test_generators(self):
        for signal in ['impulse', 'sine', 'sweep', 'silence', 'noise']:
            out = self.p / (signal + '.wav')
            args = ['generate',
                '--signal',
                signal,
                '--output',
                out,
                '--sample-rate',
                48000,
                '--channels',
                2,
                '--frames',
                17,
                '--seed',
                42]
            self.runcli(*args)
            fmt, vals = self.readwav(out)
            self.assertEqual((fmt[1], fmt[2], len(vals)), (2, 48000, 34))
            self.assertTrue(all(map(math.isfinite, vals)))
            if signal == 'impulse':
                self.assertEqual(vals, (1.0, 1.0) + (0.0,) * 32)
            if signal == 'silence':
                self.assertFalse(any(vals))
            if signal == 'noise':
                state = 42
                expected = []
                for _ in range(34):
                    state = state * 1664525 + 1013904223 & 4294967295
                    expected.append(struct.unpack('<f',
                        struct.pack('<f',
                        ((state >> 8) / 8388608 - 1) * 0.25))[0])
                self.assertEqual(vals, tuple(expected))
            if signal == 'sine':
                self.assertAlmostEqual(vals[2],
                    0.25 * math.sin(2 * math.pi * 440 / 48000),
                    places=7)
            before = out.read_bytes()
            self.runcli(*args)
            self.assertEqual(before, out.read_bytes())
        for rate in [44100, 96000]:
            out = self.p / 'custom.wav'
            self.runcli('generate',
                '--signal',
                'sine',
                '--output',
                out,
                '--sample-rate',
                rate,
                '--channels',
                1,
                '--frames',
                3,
                '--frequency',
                1000)
            fmt, vals = self.readwav(out)
            self.assertEqual(fmt[2], rate)
            self.assertAlmostEqual(vals[1], 0.25 * math.sin(2 * math.pi * 1000 / rate), places=7)
        self.runcli('generate',
            '--signal',
            'noise',
            '--output',
            self.p / 'x',
            '--sample-rate',
            48000,
            '--channels',
            9,
            '--frames',
            4,
            ok=False)

    def test_numeric_limits_and_duplicate_options(self):
        out = self.p / 'generated.wav'
        base = ['generate',
            '--signal',
            'impulse',
            '--output',
            out,
            '--sample-rate',
            48000,
            '--channels',
            1,
            '--frames',
            4]
        for key, value in [('--frames',
            '16777217'),
            ('--frames',
            '-1'),
            ('--frames',
            '18446744073709551616'),
            ('--channels',
            '0'),
            ('--sample-rate',
            'nan'),
            ('--sample-rate',
            '7999')]:
            args = base[:]
            args[args.index(key) + 1] = value
            self.runcli(*args, ok=False)
            self.assertFalse(out.exists())
        self.runcli(*base, '--frames', 4, ok=False)
        for key, value in [('--seed', '-1'), ('--frequency', 'nan'), ('--frequency', '24000')]:
            self.runcli(*base, key, value, ok=False)
        rig = self.rig('rig many\nio 1 1\n' + ''.join((f'node n{i} utility.gain\n' for i in range(129))))
        self.runcli('render',
            '--rig',
            rig,
            '--input',
            self.wav('in.wav',
            [1]),
            '--output',
            out,
            '--report',
            self.p / 'r.json',
            ok=False)

    def test_identity_float_pcm_and_metadata(self):
        rig = ROOT / 'tests/fixtures/rigs/identity.rig'
        for pcm in [False, True]:
            vals = [0, 0.999969482421875 if pcm else 1, -1, 0.25]
            inp = self.wav('in.wav', vals, pcm=pcm, extra=True)
            (fmt, actual), rep = self.render(rig, inp, block_size=3)
            self.assertEqual(actual, tuple(vals))
            self.assertEqual(fmt[2], 48000)
            self.assertEqual(rep['schemaVersion'], 1)
            for key, val in [('inputFrames',
                4),
                ('outputFrames',
                4),
                ('inputChannels',
                1),
                ('outputChannels',
                1),
                ('sampleRate',
                48000),
                ('blockSize',
                3),
                ('inputSanitized',
                0),
                ('nonFiniteOutput',
                0)]:
                self.assertEqual(rep[key], val)
            self.assertAlmostEqual(rep['rms'], math.sqrt(sum((x * x for x in vals)) / 4))
            self.assertEqual(rep['rigId'], 'identity')
            self.assertEqual(rep['peak'], max((abs(x) for x in vals)))

    def test_routing_order_parallel_and_delay(self):
        inp = self.wav('in.wav', [0.25, -0.5, 0.75, -1])
        for fixture, expected in [('gain',
            [0.5,
            -1,
            1.5,
            -2]),
            ('order-gain-square',
            [0.25,
            1,
            2.25,
            4]),
            ('order-square-gain',
            [0.125,
            0.5,
            1.125,
            2]),
            ('parallel',
            [0.75,
            -1.5,
            2.25,
            -3])]:
            (_,
                actual), _ = self.render(ROOT / f'tests/fixtures/rigs/{fixture}.rig',
                inp,
                enable_test_modules=True)
            self.assertEqual(actual, tuple(expected))
        for fixture, offset in [('latency', 17), ('delay', 240)]:
            (_,
                actual), rep = self.render(ROOT / f'tests/fixtures/rigs/{fixture}.rig',
                self.wav('imp.wav',
                [1,
                0,
                0,
                0]),
                tail_frames=260)
            self.assertEqual(len(actual), 264)
            self.assertEqual(actual[offset], 1)
            self.assertEqual(sum((abs(x) for x in actual)), 1)
            self.assertEqual(rep['latencyFrames'], 17 if fixture == 'latency' else 0)
        text = 'rig four\nio 4 4\n' + ''.join((f'node i{k} utility.input interface={k}\nnode o{k} utility.output interface={3 - k}\nconnect i{k}:out o{k}:in\n' for k in range(4)))
        (_,
            actual), _ = self.render(self.rig(text),
            self.wav('four.wav',
            [1,
            2,
            3,
            4,
            5,
            6,
            7,
            8],
            ch=4))
        self.assertEqual(actual, (4, 3, 2, 1, 8, 7, 6, 5))
        (_, actual), _ = self.render(self.rig('rig silence\nio 1 1\nnode o utility.output\n'), inp)
        self.assertEqual(actual, (0,) * 4)

    def test_sanitize_and_test_module_gate(self):
        (_,
            actual), rep = self.render(ROOT / 'tests/fixtures/rigs/identity.rig',
            self.wav('badfloats.wav',
            [float('nan'),
            float('inf'),
            -0.5]))
        self.assertEqual(actual, (0, 0, -0.5))
        self.assertEqual(rep['inputSanitized'], 2)
        self.runcli('render',
            '--rig',
            ROOT / 'tests/fixtures/rigs/order-gain-square.rig',
            '--input',
            self.wav('a.wav',
            [1]),
            '--output',
            self.p / 'x',
            '--report',
            self.p / 'r',
            ok=False)

    def test_json_paths_and_zero_frames(self):
        inp = self.wav('in"\\quoted.wav', [])
        out = self.p / 'out"\\quoted.wav'
        report = self.p / 'report.json'
        self.runcli('render',
            '--rig',
            ROOT / 'tests/fixtures/rigs/identity.rig',
            '--input',
            inp,
            '--output',
            out,
            '--report',
            report)
        result = json.loads(report.read_text())
        self.assertEqual(result['inputPath'], str(inp))
        self.assertEqual(result['outputPath'], str(out))
        self.assertEqual(result['rms'], 0)
        self.assertEqual(self.readwav(out)[1], ())

    def test_nonfinite_output_preserves_files(self):
        inp = self.wav('huge.wav', [3e+38])
        out = self.p / 'out.wav'
        report = self.p / 'report.json'
        out.write_bytes(b'old output')
        report.write_bytes(b'old report')
        self.runcli('render',
            '--rig',
            ROOT / 'tests/fixtures/rigs/gain.rig',
            '--input',
            inp,
            '--output',
            out,
            '--report',
            report,
            ok=False)
        self.assertEqual(out.read_bytes(), b'old output')
        self.assertEqual(report.read_bytes(), b'old report')

    @unittest.skipUnless(sys.platform == 'darwin', 'requires macOS immutable file flags')
    def test_immutable_report_preserves_both_old_files(self):
        inp = self.wav('in.wav', [1])
        out = self.p / 'out.wav'
        report = self.p / 'report.json'
        for locked_path, had_audio in [(report, True), (out, True), (report, False)]:
            with self.subTest(locked_path=locked_path.name, had_audio=had_audio):
                if had_audio:
                    out.write_bytes(b'previous output')
                else:
                    out.unlink()
                report.write_bytes(b'previous report')
                os.chflags(locked_path, stat.UF_IMMUTABLE)
                try:
                    result = self.runcli(
                        'render', '--rig', ROOT / 'tests/fixtures/rigs/identity.rig',
                        '--input', inp, '--output', out, '--report', report, ok=False,
                    )
                    self.assertIn('output publication failed', result.stderr)
                    if had_audio:
                        self.assertEqual(out.read_bytes(), b'previous output')
                    else:
                        self.assertFalse(out.exists())
                    self.assertEqual(report.read_bytes(), b'previous report')
                finally:
                    os.chflags(locked_path, 0)
                self.assertEqual(list(self.p.glob('*.bessel-tmp-*')), [])

    def test_invalid_utf8_rig_preserves_old_files(self):
        inp = self.wav('in.wav', [1])
        out = self.p / 'out.wav'
        report = self.p / 'report.json'
        rig = self.p / 'bad-text.rig'
        original = (ROOT / 'tests/fixtures/rigs/identity.rig').read_bytes()
        malformed = [b'\xff', b'\x80', b'\xc0\x80', b'\xed\xa0\x80',
                     b'\xf4\x90\x80\x80', b'\xe4\xb8', b'\xe4(\xa1']
        for bad in malformed:
            with self.subTest(utf8=bad):
                out.write_bytes(b'previous output')
                report.write_bytes(b'previous report')
                rig.write_bytes(original.replace(b'rig identity', b'rig ' + bad))
                self.runcli(
                    'render', '--rig', rig, '--input', inp,
                    '--output', out, '--report', report, ok=False,
                )
                self.assertEqual(out.read_bytes(), b'previous output')
                self.assertEqual(report.read_bytes(), b'previous report')

    def test_unicode_text_and_invalid_utf8_path(self):
        rig_id = '音色é"\\😀'
        rig = self.rig(
            f'rig {rig_id}\nio 1 1\nnode i utility.input\n'
            'node o utility.output\nconnect i:out o:in\n'
        )
        inp = self.wav('输入"\\😀.wav', [0.25])
        (_, samples), report = self.render(rig, inp)
        self.assertEqual(samples, (0.25,))
        self.assertEqual(report['rigId'], rig_id)
        self.assertEqual(report['inputPath'], str(inp))
        # POSIX argv may carry arbitrary bytes, even where the filesystem refuses them.
        raw_path = os.fsencode(self.p) + b'/bad-\xff.wav'
        result = subprocess.run(
            [BIN, 'generate', '--signal', 'silence', '--output', os.fsdecode(raw_path),
             '--sample-rate', '48000', '--channels', '1', '--frames', '1'],
            capture_output=True,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('UTF-8', result.stderr.decode('utf-8'))
        out_path = self.p / 'out.wav'
        report_path = self.p / 'report.json'
        old_audio = out_path.read_bytes()
        old_report = report_path.read_bytes()
        for option in ['--input', '--output', '--report', '--rig']:
            with self.subTest(invalid_path_option=option):
                args = [BIN, 'render', '--rig', str(rig), '--input', str(inp),
                        '--output', str(out_path), '--report', str(report_path)]
                args[args.index(option) + 1] = os.fsdecode(raw_path)
                result = subprocess.run(args, capture_output=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('UTF-8', result.stderr.decode('utf-8'))
                self.assertEqual(out_path.read_bytes(), old_audio)
                self.assertEqual(report_path.read_bytes(), old_report)

    def test_report_write_failure_preserves_output(self):
        inp = self.wav('in.wav', [1])
        out = self.p / 'out.wav'
        out.write_bytes(b'previous')
        report = self.p / 'missing' / 'report.json'
        self.runcli('render',
            '--rig',
            ROOT / 'tests/fixtures/rigs/identity.rig',
            '--input',
            inp,
            '--output',
            out,
            '--report',
            report,
            ok=False)
        self.assertEqual(out.read_bytes(), b'previous')
        self.assertEqual(list(self.p.glob('*.bessel-tmp-*')), [])

    def test_wav_validation_without_core(self):
        good = self.wav('good.wav', [0, 1, -1, 0.25])
        original = good.read_bytes()
        cases = []
        for offset, fmt, value in [(20,
            'H',
            6),
            (22,
            'H',
            0),
            (24,
            'I',
            0),
            (28,
            'I',
            1),
            (32,
            'H',
            1),
            (34,
            'H',
            24),
            (40,
            'I',
            15)]:
            b = bytearray(original)
            struct.pack_into('<' + fmt, b, offset, value)
            cases.append(bytes(b))
        # Check claimed chunk sizes before allocation, including a huge data payload.
        b = bytearray(original)
        struct.pack_into('<I', b, 40, 4294967280)
        cases.append(bytes(b))
        cases += [original[:12] + b'JUNK' + struct.pack('<I', 100) + b'a', original + b'x']
        for data in cases:
            bad = self.p / 'bad.wav'
            bad.write_bytes(data)
            self.runcli('compare', '--actual', bad, '--reference', good, ok=False)
        for values in [[float('nan')], [float('inf')]]:
            self.runcli('compare',
                '--actual',
                self.wav('nonfinite.wav',
                values),
                '--reference',
                self.wav('one.wav',
                [0]),
                ok=False)

    def test_compare(self):
        a = self.wav('a.wav', [0, 1, -1, 0.25])
        b = self.wav('b.wav', [0, 1, -1, 0.250001])
        metrics = json.loads(self.runcli('compare', '--actual', a, '--reference', a).stdout)
        self.assertEqual(metrics['maxAbsError'], 0)
        spec = self.p / 'spec.json'
        spec.write_text('{"maxAbsError":0.00001}')
        self.runcli('compare', '--actual', a, '--reference', b, '--spec', spec)
        self.runcli('compare', '--actual', a, '--reference', b, '--max-error', 0, ok=False)
        for text in ['{"maxAbsError":-1}',
            '{"maxAbsError":NaN}',
            '{"other":1}',
            '{}',
            '{"maxAbsError":1,"maxAbsError":2}']:
            spec.write_text(text)
            self.runcli('compare', '--actual', a, '--reference', a, '--spec', spec, ok=False)
        self.runcli('compare',
            '--actual',
            a,
            '--reference',
            self.wav('different.wav',
            [0]),
            ok=False)

    def test_rejections_preserve_outputs(self):
        inp = self.wav('in.wav', [1])
        rig = ROOT / 'tests/fixtures/rigs/identity.rig'
        out = self.p / 'out.wav'
        rep = self.p / 'report.json'
        out.write_bytes(b'keep')
        base = ['render', '--rig', rig, '--input', inp, '--output', out, '--report', rep]
        for opt, val in [('block-size', '0'), ('tail-frames', '-1')]:
            self.runcli(*base, '--' + opt, val, ok=False)
            self.assertEqual(out.read_bytes(), b'keep')
        for target in [inp, rig, rep]:
            self.runcli('render',
                '--rig',
                rig,
                '--input',
                inp,
                '--output',
                target,
                '--report',
                rep,
                ok=False)
        self.runcli('render',
            '--rig',
            rig,
            '--input',
            inp,
            '--output',
            out,
            '--report',
            inp,
            ok=False)
        alias = self.p / 'alias.wav'
        alias.symlink_to(inp)
        self.runcli('render',
            '--rig',
            rig,
            '--input',
            inp,
            '--output',
            alias,
            '--report',
            rep,
            ok=False)
        badrigs = ['bessel-rig 2\nrig x\nio 1 1\n',
            'bessel-rig 1\nrig x\nio 1 1\nnode i utility.input gain=1 gain=2\n',
            'bessel-rig 1\nrig x\nio 1 1\nnode i utility.input typo=1\n',
            'bessel-rig 1\nrig x\nio 1 1\nconnect x:out y:in\n',
            'bessel-rig 1\nrig x\nio 9 1\n',
            'bessel-rig 1\nrig x\nio 1 1\nnode i utility.gain gain=nan\n']
        for text in badrigs:
            bad = self.p / 'bad.rig'
            bad.write_text(text)
            self.runcli('render',
                '--rig',
                bad,
                '--input',
                inp,
                '--output',
                out,
                '--report',
                rep,
                ok=False)
            self.assertEqual(out.read_bytes(), b'keep')
        for data in [b'',
            b'RF64' + b'\x00' * 50,
            inp.read_bytes()[:-1],
            inp.read_bytes()[:4] + struct.pack('<I',
            4294967295) + inp.read_bytes()[8:]]:
            bad = self.p / 'bad.wav'
            bad.write_bytes(data)
            self.runcli('render',
                '--rig',
                rig,
                '--input',
                bad,
                '--output',
                out,
                '--report',
                rep,
                ok=False)
            self.assertEqual(out.read_bytes(), b'keep')
if __name__ == '__main__':
    unittest.main(verbosity=2)
