"""Guard the staged plug-in identities: the audio-track AU stays aufx Bssl Hnkl
without MIDI, the MIDI-controlled trial is a separate aumf, and the VST3 keeps
its class IDs (projects saved with it must still find it)."""
import json
from pathlib import Path
import re
import subprocess
import sys
import unittest

STAGE = Path(sys.argv.pop(1)).resolve()
VST3_CLASS_IDS = {"ABCDEF019182FAEB486E6B6C4273736C", "ABCDEF011234ABCD486E6B6C4273736C"}


def components(bundle):
    out = subprocess.run(["/usr/bin/plutil", "-extract", "AudioComponents", "json", "-o", "-",
                          str(STAGE / bundle / "Contents/Info.plist")],
                         capture_output=True, text=True, check=True).stdout
    return json.loads(out)


class PluginIdentity(unittest.TestCase):
    def test_audio_track_au_is_unchanged(self):
        (au,) = components("BESSEL Development.component")
        self.assertEqual((au["type"], au["subtype"], au["manufacturer"]), ("aufx", "Bssl", "Hnkl"))

    def test_midi_trial_is_a_separate_music_effect(self):
        (au,) = components("BESSEL Development MIDI.component")
        self.assertEqual((au["type"], au["subtype"], au["manufacturer"]), ("aumf", "Bsmc", "Hnkl"))

    def test_vst3_class_ids_are_unchanged(self):
        info = (STAGE / "BESSEL Development.vst3/Contents/Resources/moduleinfo.json").read_text()
        self.assertEqual(set(re.findall(r'"CID":\s*"([0-9A-F]{32})"', info)), VST3_CLASS_IDS)


if __name__ == "__main__":
    unittest.main()
