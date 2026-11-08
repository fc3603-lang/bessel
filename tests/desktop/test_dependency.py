"""Exercise the real dependency gate with the pinned source and foreign trees."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = Path(sys.argv.pop(1)).resolve()
GATE = ROOT / 'tools/dependencies/verify-juce.py'


class DependencyGate(unittest.TestCase):
    def run_gate(self, source):
        return subprocess.run([sys.executable, str(GATE), str(source)], capture_output=True, text=True)

    def test_pinned_real_source_matches_locked_tree(self):
        result = self.run_gate(SOURCE)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report.get('version'), '9.0.5')
        lock = json.loads((ROOT / 'third_party/juce.lock.json').read_text())
        self.assertEqual(report.get('sourceTreeSha256'), lock['sourceTreeSha256'])

    def test_missing_source_rejects(self):
        with tempfile.TemporaryDirectory(prefix='bessel-dependency-') as directory:
            result = self.run_gate(Path(directory) / 'absent')
            self.assertNotEqual(result.returncode, 0)

    def test_same_declared_version_is_insufficient_without_exact_sources(self):
        with tempfile.TemporaryDirectory(prefix='bessel-dependency-') as directory:
            source = Path(directory)
            (source / 'CMakeLists.txt').write_bytes((SOURCE / 'CMakeLists.txt').read_bytes())
            result = self.run_gate(source)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('mismatch', result.stderr.lower())


if __name__ == '__main__':
    unittest.main()
