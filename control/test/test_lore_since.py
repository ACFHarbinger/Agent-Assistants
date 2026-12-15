"""``since`` on the lore change feed comes from the request: it must never reach git or a file
name as written. Uses its own small repository, so it needs no host checkout."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from src.dashboard.lore import changes


class SinceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.box = Path(tmp.name).resolve()
        self.repo = self.box / "repo"
        self.repo.mkdir()
        self.git("init", "-q")
        for name in ("one", "two"):
            (self.repo / name).write_text(name)
            self.git("add", name)
            self.git("-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false",
                     "commit", "-q", "--no-verify", "-m", name)
        for patcher in (mock.patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.box / "data")}),
                        mock.patch.object(changes, "build_index", return_value={})):
            patcher.start()
            self.addCleanup(patcher.stop)

    def git(self, *args):
        return subprocess.run(["git", "-C", str(self.repo), *args], check=True,
                              capture_output=True, text=True).stdout.strip()

    def refused(self, since):
        with self.assertRaises(changes.LoreChangesError):
            changes.change_feed(self.repo, since=since)

    def test_an_option_is_not_passed_to_git(self):
        self.refused(f"--output={self.box / 'made'}")
        self.assertEqual([], list(self.box.glob("made*")))

    def test_a_path_cannot_leave_the_cache_folder(self):
        victim = self.box / "victim.json"
        victim.write_text('{"keep": "me"}')
        self.refused("--output=/" + "../" * 32 + str(victim).lstrip("/")[: -len(".json")])
        self.assertEqual('{"keep": "me"}', victim.read_text())

    def test_unreadable_values_are_refused(self):
        for since in ("", "nosuchrev", "HEAD\x00", "a" * 5000, "HEAD..HEAD", "HEAD:one"):
            with self.subTest(since=since[:20]):
                self.refused(since)

    def test_the_word_all_is_not_the_cached_full_feed(self):
        changes.change_feed(self.repo)
        self.refused("all")

    def test_each_spelling_of_a_revision_is_echoed_back(self):
        parent = self.git("rev-parse", "HEAD~1")
        for since in ("HEAD~1", parent, "HEAD^"):
            with self.subTest(since=since):
                feed = changes.change_feed(self.repo, since=since)
                self.assertEqual(since, feed["since"])
                self.assertEqual(["two"], [c["subject"] for c in feed["changes"]])


if __name__ == "__main__":
    unittest.main()
