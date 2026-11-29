"""tools/hal_mac.sh: HAL Mac's app is put together, set up and taken away again, all inside a
pretend home folder (nothing here touches the real ~/Applications or opens anything)."""
import os
import pathlib
import re
import stat
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools" / "hal_mac.sh"


@unittest.skipUnless(sys.platform == "darwin", "HAL Mac's app is for macOS")
class HalMacAppTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.home = pathlib.Path(self.tmp.name)
        self.program = self.home / "stand-in-program"  # it can't draw an icon: he gets the plain one
        self.program.write_text("#!/bin/sh\nexit 1\n")
        self.program.chmod(0o755)
        self.app = self.home / "Applications" / "HAL Mac.app"
        self.settings = self.home / "Library" / "Application Support" / "HAL Mac" / "config.txt"

    def tearDown(self):
        self.tmp.cleanup()

    def run_tool(self, *args):
        env = dict(os.environ, HOME=str(self.home), HAL_MAC_PROGRAM=str(self.program))
        done = subprocess.run([str(SCRIPT), *args], env=env, capture_output=True, text=True, timeout=60)
        return done.returncode, done.stdout + done.stderr

    def test_install_puts_a_proper_app_together(self):
        code, out = self.run_tool("install", "--no-build")
        self.assertEqual(code, 0, out)
        plist = self.app / "Contents" / "Info.plist"
        self.assertEqual(subprocess.run(["plutil", "-lint", str(plist)], capture_output=True).returncode, 0)
        text = plist.read_text()
        self.assertIn("NSMicrophoneUsageDescription", text)  # macOS asks in his own name, and says why
        self.assertIn("only to the speech recogniser on this computer", text)
        self.assertIn("<string>local.hal9000.mac</string>", text)
        binary = self.app / "Contents" / "MacOS" / "HAL Mac"
        self.assertEqual(binary.read_text(), self.program.read_text())
        self.assertTrue(os.access(binary, os.X_OK))
        self.assertIn("brain_host=127.0.0.1\n", self.settings.read_text())
        self.assertEqual(stat.S_IMODE(self.settings.stat().st_mode), 0o600)
        self.assertIsNone(re.search(r"[0-9a-f]{32}", out), "a key was shown")
        self.assertIn("is in ~/Applications", out)
        self.assertEqual([p.name for p in self.app.parent.iterdir()], ["HAL Mac.app"])  # nothing left beside it

    def test_install_again_replaces_him_and_keeps_his_other_settings(self):
        self.assertEqual(self.run_tool("install", "--no-build")[0], 0)
        self.settings.write_text(self.settings.read_text() + "volume=120\n")
        self.program.write_text("#!/bin/sh\nexit 2\n")
        code, out = self.run_tool("install", "--no-build")
        self.assertEqual(code, 0, out)
        self.assertIn("exit 2", (self.app / "Contents" / "MacOS" / "HAL Mac").read_text())
        self.assertIn("volume=120\n", self.settings.read_text())

    def test_something_else_of_that_name_is_left_alone(self):
        (self.app / "Contents").mkdir(parents=True)
        (self.app / "Contents" / "keep.txt").write_text("not his")
        code, out = self.run_tool("install", "--no-build")
        self.assertEqual(code, 1)
        self.assertIn("something else", out)
        self.assertTrue((self.app / "Contents" / "keep.txt").exists())
        code, out = self.run_tool("remove")
        self.assertEqual(code, 1)
        self.assertTrue((self.app / "Contents" / "keep.txt").exists())

    def test_status_and_remove(self):
        code, out = self.run_tool("status")
        self.assertEqual(code, 1)
        self.assertIn("not installed", out)
        self.run_tool("install", "--no-build")
        code, out = self.run_tool("status")
        self.assertEqual(code, 0, out)
        for part in ("installed:", "settings: the brain on port", "not running", "opens at login: no"):
            self.assertIn(part, out)
        self.assertIsNone(re.search(r"[0-9a-f]{32}", out), "a key was shown")
        code, out = self.run_tool("remove")
        self.assertEqual(code, 0, out)
        self.assertFalse(self.app.exists())
        self.assertTrue(self.settings.exists())  # his settings stay

    def test_the_login_item_opens_the_app_itself(self):
        code, out = self.run_tool("autostart", "print")
        self.assertEqual(code, 0, out)
        self.assertIn("<string>/usr/bin/open</string>", out)
        self.assertIn(f"<string>{self.app}</string>", out)
        lint = subprocess.run(["plutil", "-lint", "-"], input=out, capture_output=True, text=True)
        self.assertEqual(lint.returncode, 0, lint.stdout)
        self.assertEqual(self.run_tool("autostart")[1].strip(), "off")
        self.assertEqual(self.run_tool("open")[0], 1)  # not installed: nothing is opened

    def test_no_word_shows_how_to_use_it(self):
        code, out = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("tools/hal_mac.sh install", out)


if __name__ == "__main__":
    unittest.main()
