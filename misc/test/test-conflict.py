#!/usr/bin/env python3
"""POSIX engine tests; needs Python 3 and a C11 compiler, no curses or shell helpers."""
import errno
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
HARNESS = r'''
#define _POSIX_C_SOURCE 200809L
#include "conflict.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#undef mkdtemp
#undef rename
extern char *mkdtemp(char *);
extern int rename(const char *, const char *);
char *cm_test_mkdtemp(char *path)
{
    if (getenv("CM_FAIL_STAGE")) { errno=EACCES; return NULL; }
    return mkdtemp(path);
}
int cm_test_rename(const char *src, const char *dst)
{
    const char *base = strrchr(src, '/');
    base = base ? base+1 : src;
    if (getenv("CM_FORCE_EXDEV") && strstr(src,"/source/") && strstr(dst,"/target/")) {
        errno=EXDEV;
        return -1;
    }
    if ((getenv("CM_FAIL_COMMIT") && !strcmp(base,"new"))
        || (getenv("CM_FAIL_ROLLBACK") && !strcmp(base,"old"))) {
        errno=EIO;
        return -1;
    }
    return rename(src,dst);
}
static const char *script;
static int calls;
static struct Decision decide(const struct ConflictItem *item, void *unused)
{
    (void)unused;
    ++calls;
    if (getenv("CM_MUTATE")) {
        FILE *f = fopen(item->dst, "a");
        if (f) { fputs("changed", f); fclose(f); }
    }
    if (getenv("CM_REPLACE_PARENT")) {
        char *p = strdup(item->dst), *slash = strrchr(p, '/');
        *slash = 0;
        char backup[4096];
        snprintf(backup, sizeof(backup), "%s.saved", p);
        if (rename(p, backup) < 0 || symlink(getenv("CM_REPLACE_PARENT"), p) < 0) {
            perror("replace target parent");
            free(p);
            exit(2);
        }
        free(p);
    }
    char key = *script ? *script++ : 'c';
    bool all = key >= 'A' && key <= 'Z';
    if (all) key += 'a' - 'A';
    return (struct Decision){key == 'r' ? CM_REPLACE : key == 'm' ? CM_MERGE
                            : key == 's' ? CM_SKIP : CM_CANCEL, all};
}
static bool stop(void *unused) { (void)unused; return getenv("CM_STOP") != NULL; }
int main(int argc, char **argv)
{
    if (argc < 5) return 2;
    script = argv[2];
    struct cm_context ctx = {.decide=decide, .interrupted=stop, .moving=!strcmp(argv[1], "move")};
    int result = 0;
    for (int i=4; i<argc && !result; ++i) result = cm_transfer(&ctx, argv[i], argv[3]);
    printf("{\"result\":%d,\"error\":%d,\"completed\":%zu,\"skipped\":%zu,\"conflicts\":%zu,\"calls\":%d}\n",
           result, ctx.error, ctx.completed, ctx.skipped, ctx.conflicts, calls);
    return 0;
}
'''


class ConflictTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.build.cleanup)
        harness = Path(cls.build.name) / "harness.c"
        harness.write_text(HARNESS)
        cls.binary = Path(cls.build.name) / "engine"
        subprocess.run(shlex.split(os.environ.get("CC", "cc")) + [
            "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-O1", "-g",
            "-Dmkdtemp=cm_test_mkdtemp", "-Drename=cm_test_rename",
            *shlex.split(os.environ.get("NNN_TEST_CFLAGS", "")),
            "-I" + str(ROOT / "src"), str(harness), str(ROOT / "src/conflict.c"),
            "-o", str(cls.binary)], check=True)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.src = self.root / "source"
        self.dst = self.root / "target"
        self.src.mkdir()
        self.dst.mkdir()

    def write(self, path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def run_engine(self, sources, choices="", move=False, target=None, env=None):
        result = subprocess.run([str(self.binary), "move" if move else "copy", choices,
                                 str(target or self.dst), *map(str, sources)],
                                capture_output=True, text=True, timeout=15,
                                env={**os.environ, **(env or {})})
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(result.stdout)

    def pair(self, name="file"):
        return self.write(self.src / name, "new"), self.write(self.dst / name, "old")

    def test_copy_without_conflict(self):
        a = self.write(self.src / "a", "new")
        r = self.run_engine([a])
        self.assertEqual(r["completed"], 1)
        self.assertEqual((self.dst / "a").read_text(), "new")
        self.assertTrue(a.exists())

    def test_file_replace(self):
        a, b = self.pair()
        self.assertEqual(self.run_engine([a], "r")["result"], 0)
        self.assertEqual(b.read_text(), "new")
        self.assertEqual(a.read_text(), "new")

    def test_skip(self):
        a, b = self.pair()
        r = self.run_engine([a], "s", move=True)
        self.assertEqual(r["skipped"], 1)
        self.assertEqual(b.read_text(), "old")
        self.assertTrue(a.exists())

    def test_cancel_preserves_completed(self):
        first = self.write(self.src / "first", "first")
        a, b = self.pair()
        last = self.write(self.src / "last", "last")
        r = self.run_engine([first, a, last], "c")
        self.assertEqual(r["result"], 1)
        self.assertEqual(r["completed"], 1)
        self.assertTrue((self.dst / "first").exists())
        self.assertFalse((self.dst / "last").exists())
        self.assertEqual(b.read_text(), "old")

    def test_directory_replace_removes_target_only(self):
        a = self.write(self.src / "docs/new", "new").parent
        self.write(self.dst / "docs/old", "old")
        self.assertEqual(self.run_engine([a], "r")["result"], 0)
        self.assertFalse((self.dst / "docs/old").exists())
        self.assertEqual((self.dst / "docs/new").read_text(), "new")

    def test_merge_recurses_and_keeps_target_only(self):
        a = self.write(self.src / "docs/sub/common", "new").parents[1]
        self.write(self.dst / "docs/sub/common", "old")
        self.write(self.dst / "docs/only-target", "keep")
        self.write(self.src / "docs/only-source", "add")
        r = self.run_engine([a], "mmr")
        self.assertEqual(r["calls"], 3)
        self.assertEqual(r["result"], 0)
        self.assertEqual((self.dst / "docs/sub/common").read_text(), "new")
        self.assertTrue((self.dst / "docs/only-target").exists())
        self.assertTrue((self.dst / "docs/only-source").exists())

    def test_move_file(self):
        a, b = self.pair()
        self.assertEqual(self.run_engine([a], "r", move=True)["result"], 0)
        self.assertFalse(a.exists())
        self.assertEqual(b.read_text(), "new")

    def test_plain_move_preserves_inode(self):
        a = self.write(self.src / "a", "new")
        inode = a.stat().st_ino
        self.assertEqual(self.run_engine([a], move=True)["result"], 0)
        self.assertEqual((self.dst / "a").stat().st_ino, inode)
        self.assertFalse(a.exists())

    def test_move_unreadable_file_uses_rename(self):
        a, b = self.pair()
        inode = a.stat().st_ino
        a.chmod(0)
        self.assertEqual(self.run_engine([a], "r", move=True)["result"], 0)
        self.assertFalse(a.exists())
        self.assertEqual(b.stat().st_ino, inode)
        b.chmod(0o600)
        self.assertEqual(b.read_text(), "new")

    def test_exdev_fallback_with_injected_rename(self):
        a = self.write(self.src / "a", "new")
        r = self.run_engine([a], move=True, env={"CM_FORCE_EXDEV": "1"})
        self.assertEqual(r["result"], 0)
        self.assertFalse(a.exists())
        self.assertEqual((self.dst / "a").read_text(), "new")

    @unittest.skipUnless(Path("/dev/shm").is_dir(), "requires a second filesystem (/dev/shm)")
    def test_cross_filesystem_move(self):
        with tempfile.TemporaryDirectory(dir="/dev/shm") as directory:
            target = Path(directory)
            if target.stat().st_dev == self.src.stat().st_dev:
                self.skipTest("/dev/shm is on the source filesystem")
            a = self.write(self.src / "a", "new")
            self.assertEqual(self.run_engine([a], move=True, target=target)["result"], 0)
            self.assertFalse(a.exists())
            self.assertEqual((target / "a").read_text(), "new")

    def test_readonly_directory_preserves_data_on_permission_failure(self):
        a = self.write(self.src / "docs/new", "new").parent
        b = self.write(self.dst / "docs/old", "old").parent
        b.chmod(0o500)
        r = self.run_engine([a], "r")
        if r["result"]:
            # macOS may require write permission on the directory being renamed.
            self.assertEqual(r["error"], errno.EACCES)
            self.assertEqual((b / "old").read_text(), "old")
        else:
            self.assertEqual((b / "new").read_text(), "new")
        self.assertTrue((a / "new").exists())
        self.assertFalse(list(self.dst.glob(".nnn-copy-*")))

    def test_decision_parent_symlink_swap_is_rejected(self):
        a, b = self.pair()
        outside = self.root / "outside"
        outside.mkdir()
        os.link(b, outside / b.name)
        r = self.run_engine([a], "r", env={"CM_REPLACE_PARENT": str(outside)})
        self.assertEqual(r["error"], errno.EAGAIN)
        self.assertEqual((outside / b.name).read_text(), "old")

    def test_move_merge_removes_empty_source(self):
        a = self.write(self.src / "docs/a", "new").parent
        (self.dst / "docs").mkdir()
        self.assertEqual(self.run_engine([a], "m", move=True)["result"], 0)
        self.assertFalse(a.exists())
        self.assertTrue((self.dst / "docs/a").exists())

    def test_move_merge_skip_keeps_source(self):
        a = self.write(self.src / "docs/a", "new").parent
        self.write(self.dst / "docs/a", "old")
        r = self.run_engine([a], "ms", move=True)
        self.assertEqual(r["skipped"], 1)
        self.assertEqual((a / "a").read_text(), "new")
        self.assertEqual((self.dst / "docs/a").read_text(), "old")

    def test_apply_all_replace(self):
        a, _ = self.pair("a")
        b, _ = self.pair("b")
        r = self.run_engine([a, b], "R")
        self.assertEqual(r["calls"], 1)
        self.assertEqual(r["completed"], 2)

    def test_apply_all_merge_does_not_replace_files(self):
        a = self.write(self.src / "docs/sub/a", "new").parents[1]
        self.write(self.dst / "docs/sub/a", "old")
        r = self.run_engine([a], "Ms")
        self.assertEqual(r["calls"], 2)
        self.assertEqual((self.dst / "docs/sub/a").read_text(), "old")

    def test_invalid_file_merge_rejected(self):
        a, b = self.pair()
        r = self.run_engine([a], "m")
        self.assertEqual(r["result"], -1)
        self.assertEqual(b.read_text(), "old")

    def test_type_mismatch_replace(self):
        for source_dir in (False, True):
            with self.subTest(source_dir=source_dir):
                name = str(source_dir)
                a = self.src / name
                b = self.dst / name
                if source_dir:
                    self.write(a / "new", "new")
                    self.write(b, "old")
                else:
                    self.write(a, "new")
                    self.write(b / "old", "old")
                self.assertEqual(self.run_engine([a], "r")["result"], 0)
                self.assertEqual(b.is_dir(), source_dir)

    def test_source_symlink_not_followed(self):
        outside = self.write(self.root / "outside", "keep")
        a = self.src / "link"
        a.symlink_to(outside)
        self.assertEqual(self.run_engine([a])["result"], 0)
        self.assertTrue((self.dst / "link").is_symlink())
        self.assertEqual(outside.read_text(), "keep")

    def test_dangling_target_symlink_is_conflict(self):
        a = self.write(self.src / "file", "new")
        b = self.dst / "file"
        b.symlink_to(self.root / "missing")
        r = self.run_engine([a], "r")
        self.assertEqual(r["calls"], 1)
        self.assertFalse(b.is_symlink())
        self.assertFalse((self.root / "missing").exists())

    def test_directory_symlink_target_not_merged(self):
        a = self.write(self.src / "docs/new", "new").parent
        outside = self.root / "outside"
        self.write(outside / "keep", "keep")
        (self.dst / "docs").symlink_to(outside)
        self.assertEqual(self.run_engine([a], "m")["result"], -1)
        self.assertFalse((outside / "new").exists())

    def test_self_and_hardlink_rejected(self):
        a = self.write(self.src / "file", "new")
        self.assertEqual(self.run_engine([a], "r", target=self.src)["result"], -1)
        os.link(a, self.dst / "file")
        self.assertEqual(self.run_engine([a], "r")["result"], -1)
        self.assertEqual(a.read_text(), "new")

    def test_descendant_rejected(self):
        a = self.write(self.src / "docs/child/a", "keep").parents[1]
        self.assertEqual(self.run_engine([a], target=a / "child")["result"], -1)
        self.assertFalse((a / "child/docs").exists())

    def test_ancestor_replacement_rejected(self):
        a = self.write(self.src / "docs/sub/docs/a", "keep").parent
        self.assertEqual(self.run_engine([a], "r", target=self.src)["result"], -1)
        self.assertEqual((a / "a").read_text(), "keep")

    def test_target_changed_during_decision(self):
        a, b = self.pair()
        r = self.run_engine([a], "r", env={"CM_MUTATE": "1"})
        self.assertEqual(r["error"], errno.EAGAIN)
        self.assertEqual(b.read_text(), "oldchanged")

    def test_special_file_rejected_without_blocking(self):
        a = self.src / "fifo"
        os.mkfifo(a)
        self.assertEqual(self.run_engine([a])["result"], -1)
        self.assertFalse((self.dst / "fifo").exists())

    def test_failed_recursive_copy_preserves_both_sides(self):
        a = self.write(self.src / "docs/a", "new").parent
        os.mkfifo(a / "fifo")
        b = self.write(self.dst / "docs/old", "keep")
        self.assertEqual(self.run_engine([a], "r", move=True)["result"], -1)
        self.assertTrue((a / "a").exists())
        self.assertEqual(b.read_text(), "keep")
        self.assertFalse(list(self.dst.glob(".nnn-copy-*")))

    def test_failed_staging_never_cleans_unowned_path(self):
        a, b = self.pair()
        sentinel = self.write(self.dst / ".nnn-copy-XXXXXX/keep", "keep")
        r = self.run_engine([a], "r", env={"CM_FAIL_STAGE": "1"})
        self.assertEqual(r["error"], errno.EACCES)
        self.assertEqual(sentinel.read_text(), "keep")
        self.assertEqual(b.read_text(), "old")

    def test_failed_commit_restores_old_target(self):
        a, b = self.pair()
        r = self.run_engine([a], "r", move=True,
                            env={"CM_FAIL_COMMIT": "1", "CM_FORCE_EXDEV": "1"})
        self.assertEqual(r["error"], errno.EIO)
        self.assertEqual(b.read_text(), "old")
        self.assertEqual(a.read_text(), "new")
        self.assertFalse(list(self.dst.glob(".nnn-copy-*")))

    def test_failed_rollback_keeps_recoverable_backup(self):
        a, b = self.pair()
        r = self.run_engine([a], "r", env={"CM_FAIL_COMMIT": "1", "CM_FAIL_ROLLBACK": "1"})
        self.assertEqual(r["error"], errno.EIO)
        self.assertFalse(b.exists())
        backup, = self.dst.glob(".nnn-copy-*/old")
        self.assertEqual(backup.read_text(), "old")
        self.assertEqual(a.read_text(), "new")

    def test_literal_filenames(self):
        for name in ("space name", "quote'", "line\nbreak", "한글", "$(touch marker)", "-rf"):
            a, b = self.pair(name)
            self.assertEqual(self.run_engine([a], "r")["result"], 0)
            self.assertEqual(b.read_text(), "new")
        self.assertFalse((ROOT / "marker").exists())

    def test_metadata_and_empty_directory(self):
        a = self.write(self.src / "a", "new")
        a.chmod(0o751)
        os.utime(a, (1000000000, 1000000000))
        empty = self.src / "empty"
        empty.mkdir()
        self.assertEqual(self.run_engine([a, empty])["result"], 0)
        self.assertEqual((self.dst / "a").stat().st_mode & 0o777, 0o751)
        self.assertEqual(int((self.dst / "a").stat().st_mtime), 1000000000)
        self.assertTrue((self.dst / "empty").is_dir())

    def test_interrupt_before_work(self):
        a, b = self.pair()
        self.assertEqual(self.run_engine([a], "r", env={"CM_STOP": "1"})["result"], 1)
        self.assertEqual(b.read_text(), "old")

    def test_unreadable_source(self):
        a, b = self.pair()
        a.chmod(0)
        self.addCleanup(a.chmod, 0o600)
        r = self.run_engine([a], "r")
        self.assertEqual(r["error"], errno.EACCES)
        self.assertEqual(b.read_text(), "old")

    def test_unwritable_destination(self):
        a = self.write(self.src / "a", "new")
        self.dst.chmod(0o500)
        self.addCleanup(self.dst.chmod, 0o700)
        self.assertEqual(self.run_engine([a])["error"], errno.EACCES)
        self.assertFalse((self.dst / "a").exists())


if __name__ == "__main__":
    unittest.main()
