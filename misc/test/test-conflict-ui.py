#!/usr/bin/env python3
"""Exercise the real nnn p/v integration in a pseudo-terminal, on isolated files."""
import fcntl
import os
from pathlib import Path
import select
import shlex
import shutil
import signal
import struct
import subprocess
import tempfile
import termios
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
BIN = Path(os.environ.get("NNN_TEST_BINARY", ROOT / "nnn")).resolve()

# Capture ncurses' physical screen, rather than accepting a substring anywhere
# in the terminal history. No production hooks or third-party emulator needed.
SCREEN_HARNESS = r'''
#define wgetch cm_audit_wgetch
#define main cm_nnn_main
#include NNN_TEST_SOURCE
#undef main
#undef wgetch
extern int wgetch(WINDOW *);

int cm_audit_wgetch(WINDOW *win)
{
    const char *path = getenv("NNN_TEST_SCREEN");
    if (path) {
        int rows, cols, y, x;
        getmaxyx(curscr, rows, cols);
        getyx(curscr, y, x);
        char temporary[4096];
        snprintf(temporary, sizeof(temporary), "%s.tmp", path);
        FILE *file = fopen(temporary, "wb");
        if (file) {
            fprintf(file, "%d %d\n", rows, cols);
            for (int row = 0; row < rows; ++row) {
                for (int col = 0; col < cols; ++col) {
                    unsigned int ch = mvwinch(curscr, row, col) & A_CHARTEXT;
                    fputc(ch >= 32 && ch < 127 ? (int)ch : '?', file);
                }
                fputc('\n', file);
            }
            fclose(file);
            rename(temporary, path);
        }
        wmove(curscr, y, x);
    }
    return wgetch(win);
}

int main(int argc, char **argv) { return cm_nnn_main(argc, argv); }
'''


class ConflictUITest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory(prefix="nnn-screen-")
        cls.addClassCleanup(cls.build.cleanup)
        harness = Path(cls.build.name) / "screen.c"
        harness.write_text(SCREEN_HARNESS)
        cls.screen_binary = Path(cls.build.name) / "nnn-screen"
        source = Path(os.environ.get("NNN_TEST_SOURCE", ROOT / "src/nnn.c")).resolve()
        curses = "-lncurses"
        if shutil.which("pkg-config"):
            flags = subprocess.run(["pkg-config", "--cflags", "--libs", "ncursesw"],
                                   capture_output=True, text=True)
            if flags.returncode == 0:
                curses = flags.stdout
        subprocess.run(shlex.split(os.environ.get("CC", "cc")) + [
            "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-DNORL", "-O1",
            '-DNNN_TEST_SOURCE="' + str(source) + '"', str(harness),
            str(source.with_name("conflict.c")), "-o", str(cls.screen_binary),
            *shlex.split(curses), "-lpthread"], check=True)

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

    def start(self, sources, move=False, rows=28, cols=100, audit=False):
        self.selection.write_bytes(b"\0".join(os.fsencode(p) for p in sources))
        self.master, slave = os.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        env = {k: v for k, v in os.environ.items() if not k.startswith("NNN_")}
        env.update(TERM="xterm-256color", XDG_CONFIG_HOME=str(self.config),
                   NNN_SEL=str(self.selection), NNN_TRASH="", LANG="en_US.UTF-8")
        self.snapshot = self.root / "screen.txt"
        if audit:
            env["NNN_TEST_SCREEN"] = str(self.snapshot)
        binary = self.screen_binary if audit else BIN
        self.proc = subprocess.Popen([str(binary), "-Q", str(self.dst)], stdin=slave,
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

    def wait_for_dialog(self):
        self.wait_for(b"conflict #")
        self.wait_for(b"Esc Cancel")  # last dialog row: the whole frame has arrived

    def screen(self, rows, cols, text):
        deadline = time.monotonic() + 6
        last = ""
        while time.monotonic() < deadline:
            if self.snapshot.exists():
                last = self.snapshot.read_text()
                if last.startswith(f"{rows} {cols}\n") and text in last:
                    return last.splitlines()[1:]
            # Drain terminal output so rendering cannot block behind the PTY.
            if select.select([self.master], [], [], 0.05)[0]:
                self.output += os.read(self.master, 65536)
        self.fail(f"Expected {rows}x{cols} screen containing {text!r}:\n{last}")

    def resize(self, rows, cols):
        self.output = b""
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        os.kill(self.proc.pid, signal.SIGWINCH)

    def assert_clean_dialog(self, rows, cols):
        screen = self.screen(rows, cols, "conflict #")
        top, left = (rows - 17) // 2, (cols - min(cols, 100)) // 2
        for row, line in enumerate(screen):
            outside = line if row < top or row >= top + 17 else line[:left] + line[left + min(cols, 100):]
            self.assertFalse(outside.strip(), f"Old window outside current dialog, row {row}: {line!r}")
        self.assertEqual("\n".join(screen).count("conflict #"), 1)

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
        self.wait_for_dialog()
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
        self.wait_for_dialog()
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
        self.wait_for_dialog()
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
        self.wait_for_dialog()
        self.send(b"s \r")
        self.wait_for(b"Finished")
        self.assertIn(b"skipped 2", self.output)
        self.assertEqual(b.read_text(), "old")
        self.assertEqual(d.read_text(), "old")
        self.finish()

    def test_escape_cancels(self):
        a, b = self.pair()
        self.start([a])
        self.wait_for_dialog()
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_tab_selection_and_move_replace(self):
        a, b = self.pair()
        self.start([a], move=True)
        self.wait_for_dialog()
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
        self.wait_for_dialog()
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
        self.wait_for_dialog()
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
        self.wait_for(b"conflict #")  # may interrupt while the rest is painting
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
        self.wait_for_dialog()
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_minimum_terminal_size(self):
        a, b = self.pair()
        self.start([a], rows=17, cols=64)
        self.wait_for_dialog()
        self.send(b"s\r")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_control_character_filename_is_escaped(self):
        a, b = self.pair("line\nbreak")
        self.start([a])
        self.wait_for_dialog()
        self.assertIn(b"line^Jbreak", self.output)
        self.send(b"r\r")
        self.wait_for(b"Y confirms")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "new")
        self.finish()

    def test_repeated_resize_removes_old_windows(self):
        a, b = self.pair()
        self.start([a], rows=28, cols=100, audit=True)
        self.screen(28, 100, "conflict #")
        for rows, cols in ((36, 131), (61, 223), (25, 80), (48, 191), (17, 64)):
            self.resize(rows, cols)
            self.assert_clean_dialog(rows, cols)
        self.send(b"\x1b")
        screen = "\n".join(self.screen(17, 64, "Cancelled"))
        self.assertNotIn("conflict #", screen)
        self.assertNotIn("qqqqqqqq", screen)
        self.assertEqual(b.read_text(), "old")
        self.finish()

    def test_shrink_from_dialog_shows_complete_clean_notice(self):
        a, b = self.pair()
        self.start([a], audit=True)
        self.screen(28, 100, "conflict #")
        self.resize(11, 60)
        screen = self.screen(11, 60, "enlarge terminal")
        self.assertIn("64x17", screen[0])
        self.assertIn("Esc cancels", screen[0])
        self.assertFalse(any(line.strip() for line in screen[1:]), screen)
        self.resize(48, 191)
        self.assert_clean_dialog(48, 191)
        self.send(b"\x1b")
        self.screen(48, 191, "Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()


    def test_compact_comparison_at_minimum_width(self):
        a, b = self.pair("x" * 140 + "-report.txt")
        b.write_bytes(b"o" * 4096)
        self.start([a], rows=17, cols=64, audit=True)
        screen = self.screen(17, 64, "All remaining")
        self.assert_clean_dialog(17, 64)
        self.assertIn("Source", screen[3][:32])
        self.assertIn("Target", screen[3][32:])
        self.assertEqual(screen[4].count("report.txt"), 2)
        self.assertIn("...", screen[4][:32])
        self.assertIn("3 B", screen[7][:32])
        self.assertIn("4.0 KiB", screen[7][32:])
        self.assertIn("[Esc] Cancel", screen[10])
        self.assertIn("(Space)", screen[13])
        self.assertIn("Esc Cancel", screen[15])
        self.assertNotIn("sizes are not recursive", "\n".join(screen))
        self.assertNotIn("Done 0", "\n".join(screen))
        self.send(b"\r")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.stat().st_size, 4096)
        self.finish()

    def test_directory_comparison_omits_misleading_byte_totals(self):
        a, b = self.src / "docs", self.dst / "docs"
        a.mkdir()
        b.mkdir()
        (a / "new.txt").write_bytes(b"a" * 8192)
        (b / "keep.txt").write_text("keep")
        self.start([a], audit=True)
        screen = self.screen(28, 100, "All remaining")
        top = (28 - 17) // 2
        self.assertIn("directory", screen[top + 6])
        self.assertEqual(screen[top + 7].count("--"), 2)
        self.assertIn("All remaining directory conflicts", screen[top + 13])
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.assertTrue((b / "keep.txt").exists())
        self.finish()

    def test_help_tracks_selection_and_apply_all_scope(self):
        a, b = self.pair()
        self.start([a], audit=True)
        self.screen(28, 100, "Stop remaining work")
        self.send(b"r")
        screen = self.screen(28, 100, "target-only contents")
        self.assertNotIn("Stop remaining work", "\n".join(screen))
        self.send(b" ")
        screen = self.screen(28, 100, "[x] All remaining")
        self.assertIn("[x] All remaining file conflicts", "\n".join(screen))
        self.send(b"\r")
        self.screen(28, 100, "Y confirms")
        self.assertEqual(b.read_text(), "old")
        self.send(b"n")
        self.screen(28, 100, "target-only contents")
        self.assertEqual(b.read_text(), "old")
        self.send(b"\x1b")
        self.wait_for(b"Cancelled")
        self.finish()

    def test_wide_filename_keeps_the_dialog_inside_its_bounds(self):
        a, b = self.pair("\uac00\ub098" * 30 + "-report.txt")
        self.start([a], rows=17, cols=64, audit=True)
        screen = self.screen(17, 64, "All remaining")
        self.assert_clean_dialog(17, 64)
        self.assertEqual(screen[4].count("report.txt"), 2)
        self.assertIn("[Esc] Cancel", screen[10])
        self.send(b"\r")
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()



    def test_sigint_cancels_small_terminal(self):
        a, b = self.pair()
        self.start([a], rows=12, cols=50)
        self.wait_for(b"enlarge terminal")
        os.kill(self.proc.pid, signal.SIGINT)
        self.wait_for(b"Cancelled")
        self.assertEqual(b.read_text(), "old")
        self.finish()



    def test_replace_confirmation_waits_for_user(self):
        a, b = self.pair()
        self.start([a], audit=True)
        self.screen(28, 100, "All remaining")
        self.send(b"r\r")
        self.screen(28, 100, "Y confirms")
        time.sleep(0.35)  # the input poll must not dismiss the confirmation
        self.screen(28, 100, "Y confirms")
        self.assertEqual(b.read_text(), "old")
        self.send(b"y")
        self.wait_for(b"Finished")
        self.assertEqual(b.read_text(), "new")
        self.finish()



if __name__ == "__main__":
    unittest.main()
