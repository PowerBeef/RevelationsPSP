"""Exercise the repository guards in disposable, offline Git repositories."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

import check_source


ROOT = Path(__file__).resolve().parents[1]


class SourceOnly(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.work = self.root / "work"
        self.work.mkdir()
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1",
                        GIT_ALLOW_PROTOCOL="file")
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "Local fixture")
        self.git("config", "user.email", "test@example.invalid")
        (self.work / "tools").mkdir()
        shutil.copy(ROOT / ".gitignore", self.work)
        shutil.copy(ROOT / "tools/check_source.py", self.work / "tools")
        shutil.copytree(ROOT / ".githooks", self.work / ".githooks")
        self.info = self.work / "README.md"
        self.info.write_text("Test repository\n")

    def git(self, *args, fail=False):
        result = subprocess.run(["git", *args], cwd=self.work, env=self.env,
                                text=True, capture_output=True)
        if fail:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Source check blocked", result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def enable(self):
        self.git("config", "--local", "core.hooksPath", ".githooks")

    def test_default_deny(self):
        blocked = ["game.3DS", "cart.cia", "build/encoded.c", "build/EBOOT.PBP",
                   "tools/door.tex", "docs/clip.mp4", "runtime/episode/mesh.inc",
                   "tests/shot.png", "game.arc", ".env", "profile/save.bin", "take.ctm"]
        self.assertEqual(self.git("check-ignore", "--", *blocked).splitlines(), blocked)
        self.enable()
        self.git("add", "--", "README.md", "tools/check_source.py", ".gitignore", ".githooks")
        self.git("commit", "-qm", "Text only")
        self.git("init", "--bare", "-q", "../clean.git")
        self.git("push", "-q", "../clean.git", "HEAD:refs/heads/main")
        self.assertIn("refs/heads/main", self.git("ls-remote", "../clean.git"))

    def test_force_added_ignored_file(self):
        self.enable()
        (self.work / "dummy.PBP").write_text("Synthetic file")
        self.git("add", "-f", "--", "dummy.PBP")
        self.git("commit", "-qm", "Disallowed path", fail=True)

    def test_working_check_includes_new_and_unstaged_sources(self):
        self.git("add", "--", "README.md")
        self.git("commit", "-qm", "Clean index")
        def check():
            return subprocess.run([sys.executable,"tools/check_source.py","--working"],
                                  cwd=self.work, env=self.env, capture_output=True, text=True)
        (self.work/"ignored.bin").write_bytes(b"\0")
        self.assertEqual(check().returncode, 0)
        new = self.work/"tools/new.py"
        new.write_bytes(b"example\0")
        self.assertIn("new.py",check().stderr)
        new.write_text("# example\n")
        self.info.write_bytes(b"\0")
        self.assertIn("README.md",check().stderr)

    def test_staged_blob_is_checked_even_after_worktree_repair(self):
        self.enable()
        for content in (b"a\0b", b"\xff", b"z" * (check_source.MAX_BYTES + 1),
                        b"version https://git-lfs.github.com/spec/v1\n",
                        b"data:image/png;" + b"base64,AAAA", b"0xff," * 64,
                        (b"A" * 76 + b"\n") * 4):
            with self.subTest(length=len(content)):
                self.info.write_bytes(content)
                self.git("add", "--", "README.md")
                self.info.write_text("Clean working copy\n")
                self.git("commit", "-qm", "Disguised payload", fail=True)

    def test_symlink(self):
        self.enable()
        (self.work / "tools/alias.py").symlink_to("../README.md")
        self.git("add", "--", "tools/alias.py")
        self.git("commit", "-qm", "Symlink", fail=True)

    def test_deleted_content_in_earlier_commit_still_blocks_transfer(self):
        # Simulate imported history created before the hooks were enabled.
        self.info.write_bytes(b"dummy\0payload")
        self.git("add", "--", "README.md")
        self.git("commit", "-qm", "Unsafe historical version")
        self.info.write_text("Clean tip\n")
        self.enable()
        self.git("add", "--", "README.md")
        self.git("commit", "-qm", "Clean version")
        self.git("init", "--bare", "-q", "../blocked.git")
        self.git("push", "-q", "../blocked.git", "HEAD:refs/heads/main", fail=True)
        self.assertEqual(self.git("ls-remote", "../blocked.git"), "")
        self.assertFalse(any((self.root / "blocked.git/objects").glob("*/*")))
