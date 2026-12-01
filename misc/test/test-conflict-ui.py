#!/usr/bin/env python3
"""Exercise the real nnn p/v integration in a pseudo-terminal, on isolated files."""
import fcntl
import os
from pathlib import Path
import select
import struct
import subprocess
import tempfile
import termios
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
BIN = Path(os.environ.get("NNN_TEST_BINARY", ROOT / "nnn")).resolve()


class ConflictUITest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="nnn-ui-", dir="/tmp")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.src, self.dst = self.root / "source", self.root / "target"
        self.src.mkdir()
        self.dst.mkdir()
        self.config = self.root / "config"
        self.config.mkdir()
        self.selection = self.root / "selection"
        self.master = None
        self.proc = None
        self.output = b""
        self.addCleanup(self.close)

    def close(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        if self.master is not None:
            os.close(self.master)

    def pair(self, name="report.txt"):
        a, b = self.src / name, self.dst / name
        a.write_text("new")
        b.write_text("old")
        return a, b

    def start(self, sources, move=False, rows=28, cols=100):
        self.selection.write_bytes(b"\0".join(os.fsencode(p) for p in sources))
        self.master, slave = os.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        env = {k: v for k, v in os.environ.items() if not k.startswith("NNN_")}
        env.update(TERM="xterm-256color", XDG_CONFIG_HOME=str(self.config),
                   NNN_SEL=str(self.selection), NNN_TRASH="", LANG="en_US.UTF-8")
        self.proc = subprocess.Popen([str(BIN), "-Q", str(self.dst)], stdin=slave,
                                     stdout=slave, stderr=slave, env=env, start_new_session=True)
        os.close(slave)
        self.wait_for(b"target")
        self.send(b"v" if move else b"p")

    def send(self, data):
        self.output = b""
        os.write(self.master, data)

    def wait_for(self, text):
        deadline = time.monotonic() + 6
        while text not in self.output and time.monotonic() < deadline:
            if select.select([self.master], [], [], 0.1)[0]:
                try:
                    data = os.read(self.master, 65536)
                except OSError:
                    break
                if not data:
                    break
                self.output += data
        self.assertIn(text, self.output, self.output.decode(errors="replace"))

    def finish(self):
        self.send(b"x")  # dismiss operation summary
        time.sleep(0.1)
        self.send(b"q")
        deadline = time.monotonic() + 5
        # Drain the PTY while the process restores the terminal on exit.
        while self.proc.poll() is None and time.monotonic() < deadline:
            if select.select([self.master], [], [], 0.1)[0]:
                try:
                    data = os.read(self.master, 65536)
                except OSError:
                    break
                if not data:
                    break
                self.output += data
        self.assertEqual(self.proc.wait(timeout=1), 0)

    def test_replace_requires_confirmation(self):
        a, b = self.pair()
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.assertIn(b"Source", self.output)
        self.assertIn(b"Modified", self.output)
        self.send(b"r\r")
        self.wait_for(b"Y confirms")
        self.assertEqual(b.read_text(), "old")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "new")
        self.assertEqual(self.selection.read_bytes(), b"")
        self.finish()

    def test_enter_defaults_to_cancel(self):
        a, b = self.pair()
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.send(b"\r")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.assertTrue(self.selection.exists())
        self.finish()

    def test_skip_move_preserves_source(self):
        a, b = self.pair()
        self.start([a], move=True)
        self.wait_for(b"MOVE")
        self.send(b"s\r")
        self.wait_for(b"Finished")
        self.assertIn(b"skipped 1", self.output)
        self.assertTrue(a.exists())
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_merge_then_nested_replace(self):
        a = self.src / "docs"
        b = self.dst / "docs"
        a.mkdir()
        b.mkdir()
        (a / "common").write_text("new")
        (b / "common").write_text("old")
        (b / "keep").write_text("keep")
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.send(b"m\r")
        self.wait_for(b"conflict #2")
        self.send(b"r\r")
        self.wait_for(b"Y confirms")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertEqual((b / "common").read_text(), "new")
        self.assertEqual((b / "keep").read_text(), "keep")
        self.finish()

    def test_apply_all_skip(self):
        a, b = self.pair("a")
        c, d = self.pair("b")
        self.start([a, c])
        self.wait_for(b"Conflict Manager")
        self.send(b"s \r")
        self.wait_for(b"Finished")
        self.assertIn(b"skipped 2", self.output)
        self.assertEqual(b.read_text(), "old")
        self.assertEqual(d.read_text(), "old")
        self.finish()

    def test_escape_cancels(self):
        a, b = self.pair()
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_tab_selection_and_move_replace(self):
        a, b = self.pair()
        self.start([a], move=True)
        self.wait_for(b"Conflict Manager")
        self.send(b"\t\r")
        self.wait_for(b"Y confirms")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertFalse(a.exists())
        self.assertEqual(b.read_text(), "new")
        self.finish()

    def test_arrow_selection_skip(self):
        a, b = self.pair()
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.send(b"\x1bOD\r")  # application-mode left arrow: Cancel -> Skip
        self.wait_for(b"Finished")
        self.assertIn(b"skipped 1", self.output)
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_cancel_removes_completed_roots_from_selection(self):
        first = self.src / "first"
        first.write_text("first")
        a, b = self.pair()
        self.start([first, a], move=True)
        self.wait_for(b"Conflict Manager")
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertFalse(first.exists())
        self.assertTrue((self.dst / "first").exists())
        self.assertEqual(self.selection.read_bytes(), os.fsencode(a))
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_permission_failure_retains_selection(self):
        a, b = self.pair()
        a.chmod(0)
        self.start([a])
        self.wait_for(b"Failed:")
        self.assertEqual(b.read_text(), "old")
        self.assertEqual(self.selection.read_bytes(), os.fsencode(a))
        self.finish()

    def test_sigint_cancels_dialog(self):
        import signal
        a, b = self.pair()
        self.start([a])
        self.wait_for(b"Conflict Manager")
        os.kill(self.proc.pid, signal.SIGINT)
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_small_terminal_and_resize(self):
        a, b = self.pair()
        self.start([a], rows=12, cols=50)
        self.wait_for(b"enlarge terminal")
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", 28, 100, 0, 0))
        import signal
        os.kill(self.proc.pid, signal.SIGWINCH)
        self.wait_for(b"Conflict Manager")
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_minimum_terminal_size(self):
        a, b = self.pair()
        self.start([a], rows=19, cols=64)
        self.wait_for(b"Conflict Manager")
        self.send(b"s\r")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_control_character_filename_is_escaped(self):
        a, b = self.pair("line\nbreak")
        self.start([a])
        self.wait_for(b"Conflict Manager")
        self.assertIn(b"line^Jbreak", self.output)
        self.send(b"r\r")
        self.wait_for(b"Y confirms")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "new")
        self.finish()


if __name__ == "__main__":
    unittest.main()
