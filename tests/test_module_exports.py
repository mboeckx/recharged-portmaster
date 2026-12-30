"""Every entry the host looks up in the game module is one the module exports.

A name missing from the version script is found by no build: the host takes the
entry for one the module does not have and goes on without it.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ModuleExports(unittest.TestCase):
    def test_every_lookup_is_exported(self):
        exports = (ROOT / "tests/diagnostics/original_game_audio_initialize_exports.map").read_text()
        names = set()
        for source in (ROOT / "src").rglob("*.cpp"):
            names |= set(re.findall(r'FindNativeModuleSymbol\([^)]*?"(\w+)"', source.read_text(errors="ignore")))
        self.assertIn("charged_menu_dpad", names)
        self.assertEqual([], sorted(n for n in names if not re.search(r"\b%s;" % n, exports)))


if __name__ == "__main__":
    unittest.main()
