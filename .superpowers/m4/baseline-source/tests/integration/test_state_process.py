"""Independent child processes: fixed-input output after native state restoration."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

PROBE = Path(sys.argv.pop(1)).resolve()


class StateProcesses(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="bessel-state-process-")
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        result = self.run_probe("--fixture", self.directory)
        self.assertEqual(result.returncode, 0, result.stderr)

    def run_probe(self, *args):
        return subprocess.run([str(PROBE), *map(str, args)], capture_output=True, text=True, timeout=25)

    def read_samples(self, path):
        raw = path.read_bytes()
        self.assertEqual(len(raw), 128 * 4)
        return struct.unpack("<128f", raw)

    def assert_constant(self, path, expected):
        for sample in self.read_samples(path):
            self.assertAlmostEqual(sample, expected, delta=1e-6)

    def test_daw_restore_in_separate_process_reproduces_actual_samples(self):
        target = self.directory / "restored.f32"
        result = self.run_probe("--restore", self.directory / "committed.daw", target)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assert_constant(self.directory / "source.f32", .4)
        self.assertEqual(target.read_bytes(), (self.directory / "source.f32").read_bytes())
        report = json.loads(result.stdout)
        self.assertEqual(report["rigId"], "state-fixture")
        self.assertEqual(report["scene"], "B")
        self.assertEqual(report["pendingDraftApplied"], False)
        self.assertTrue(report["macroHasValue"])
        self.assertAlmostEqual(report["macroPosition"], .3, delta=1e-6)

    def test_preset_save_excludes_temporary_stomp_and_restores_default_scene(self):
        target = self.directory / "preset.f32"
        result = self.run_probe("--restore", self.directory / "saved.preset", target)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assert_constant(target, 1.0)
        report = json.loads(result.stdout)
        self.assertEqual(report["scene"], "A")
        self.assertFalse(report["macroHasValue"])

    def test_bad_or_newer_state_does_not_overwrite_existing_output(self):
        raw = (self.directory / "committed.daw").read_bytes()
        for kind, damaged in [("checksum", raw[:-1] + bytes([raw[-1] ^ 0x7f])),
                              ("new-version", raw[:9] + b"\x7f" + raw[10:]),
                              ("truncated", raw[:70])]:
            with self.subTest(kind=kind):
                source, target = self.directory / kind, self.directory / "protected.f32"
                source.write_bytes(damaged)
                target.write_bytes(b"KEEP ORIGINAL")
                result = self.run_probe("--restore", source, target)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(target.read_bytes(), b"KEEP ORIGINAL")
                self.assertEqual(source.read_bytes(), damaged)

    def test_native_restore_accepts_unicode_paths_without_ui(self):
        source, target = self.directory / "音色 é.daw", self.directory / "恢复.f32"
        shutil.copyfile(self.directory / "committed.daw", source)
        result = self.run_probe("--restore", source, target)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assert_constant(target, .4)


if __name__ == "__main__":
    unittest.main()
