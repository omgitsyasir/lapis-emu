#!/usr/bin/env python3
"""Tests of scripts/fixtures_check.py. Run with `python scripts/fixtures_check.py --self-test`."""
import contextlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fixtures_check as fc  # noqa: E402

OK = b'{\n  "description": "ok"\n}\n'


class Tree:
    """A repo with vendored fixtures and a lapis-core beside it, in a temp dir."""

    def __init__(self, base, pin="v1", tag="v1"):
        self.repo = Path(base) / "repo"
        self.core = Path(base) / "lapis-core"
        self.vendored = self.repo / fc.VENDORED
        (self.vendored / "ipc").mkdir(parents=True)
        (self.core / fc.CORE_FIXTURES / "ipc").mkdir(parents=True)
        (self.repo / ".github/workflows").mkdir(parents=True)
        (self.repo / fc.WORKFLOW).write_text(f"env:\n  LAPIS_CORE_REF: {pin}\n", encoding="utf-8")
        (self.vendored / fc.SOURCE).write_text(f"lapis-core {tag} (commit x)\n", encoding="utf-8")
        for rel in ("README.md", "ipc/stats-updated-ok.json"):
            self.both(rel, OK)

    def both(self, rel, data, theirs=None):
        (self.vendored / rel).write_bytes(data)
        (self.core / fc.CORE_FIXTURES / rel).write_bytes(data if theirs is None else theirs)

    def run(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.dict(os.environ, {"LAPIS_CORE_DIR": ""}):
            code = fc.run(["--core", str(self.core), *argv], root=self.repo)
        return code, out.getvalue()


class Check(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.tree = Tree(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_identical_is_ok(self):
        code, out = self.tree.run()
        self.assertEqual(code, 0, out)
        self.assertIn("fixtures-check: OK (2 files", out)

    def test_crlf_is_the_same(self):
        self.tree.both("ipc/stats-updated-ok.json", OK.replace(b"\n", b"\r\n"), OK)
        self.assertEqual(self.tree.run()[0], 0)

    def test_a_differing_file_is_reported(self):
        self.tree.both("ipc/stats-updated-ok.json", OK, OK.replace(b"ok", b"changed"))
        code, out = self.tree.run()
        self.assertEqual(code, 1)
        self.assertIn("ipc/stats-updated-ok.json: differs from lapis-core", out)

    def test_a_file_missing_upstream_is_reported(self):
        (self.tree.vendored / "ipc/user-identity-gone.json").write_bytes(OK)
        code, out = self.tree.run()
        self.assertEqual(code, 1)
        self.assertIn("ipc/user-identity-gone.json: not in lapis-core", out)

    def test_an_unvendored_stats_fixture_is_reported(self):
        (self.tree.core / fc.CORE_FIXTURES / "ipc/stats-updated-new.json").write_bytes(OK)
        (self.tree.core / fc.CORE_FIXTURES / "ipc/session-info-ok.json").write_bytes(OK)
        code, out = self.tree.run()
        self.assertEqual(code, 1)
        self.assertIn("ipc/stats-updated-new.json: in lapis-core but not vendored", out)
        self.assertNotIn("session-info-ok", out)

    def test_an_unvendored_prepare_fixture_is_reported(self):
        prepare = self.tree.core / fc.CORE_FIXTURES / "sidecar/prepare"
        prepare.mkdir(parents=True)
        (prepare / "ok.json").write_bytes(OK)
        acquire = self.tree.core / fc.CORE_FIXTURES / "sidecar/acquire"
        acquire.mkdir(parents=True)
        (acquire / "ok.json").write_bytes(OK)
        code, out = self.tree.run()
        self.assertEqual(code, 1)
        self.assertIn("sidecar/prepare/ok.json: in lapis-core but not vendored", out)
        self.assertNotIn("sidecar/acquire", out)

    def test_update_vendors_a_missing_watched_fixture(self):
        prepare = self.tree.core / fc.CORE_FIXTURES / "sidecar/prepare"
        prepare.mkdir(parents=True)
        (prepare / "error.json").write_bytes(OK.replace(b"ok", b"error"))
        (self.tree.core / fc.CORE_FIXTURES / "ipc/session-info-ok.json").write_bytes(OK)
        code, out = self.tree.run("--update")
        self.assertEqual(code, 0, out)
        vendored = self.tree.vendored / "sidecar/prepare/error.json"
        self.assertEqual(vendored.read_bytes(), OK.replace(b"ok", b"error"))
        self.assertFalse((self.tree.vendored / "ipc/session-info-ok.json").exists())
        self.assertIn("fixtures-check: OK (3 files", out)

    @unittest.skipUnless(shutil.which("git"), "git is not installed")
    def test_names_at_a_ref_come_from_git(self):
        prepare = self.tree.core / fc.CORE_FIXTURES / "sidecar/prepare"
        prepare.mkdir(parents=True)
        (prepare / "ok.json").write_bytes(OK)
        (prepare / "notes.txt").write_bytes(OK)
        git = ["git", "-C", str(self.tree.core), "-c", "user.name=t", "-c", "user.email=t@t",
               "-c", "commit.gpgsign=false"]
        subprocess.run(git[:3] + ["init", "-q"], check=True)
        subprocess.run(git + ["add", "-A"], check=True)
        subprocess.run(git + ["commit", "-q", "-m", "x"], check=True)
        (prepare / "later.json").write_bytes(OK)
        core = fc.Core(self.tree.core, "HEAD")
        self.assertEqual(core.names("sidecar/prepare"), ["ok.json"])
        self.assertEqual(core.names("sidecar/none"), [])
        self.assertEqual(fc.Core(self.tree.core).names("sidecar/prepare"),
                         ["later.json", "ok.json"])

    def test_the_pin_and_the_source_move_together(self):
        (self.tree.repo / fc.WORKFLOW).write_text("env:\n  LAPIS_CORE_REF: v2\n", encoding="utf-8")
        code, out = self.tree.run()
        self.assertEqual(code, 1)
        self.assertIn("SOURCE.txt names lapis-core v1 but .github/workflows/verify.yml pins v2", out)

    def test_no_core_skips_unless_required(self):
        missing = Path(self.temp.name) / "nowhere"
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(fc.run(["--core", str(missing)], root=self.tree.repo), 0)
            self.assertEqual(fc.run(["--core", str(missing), "--require"], root=self.tree.repo), 1)
        self.assertIn("fixtures-check: skipped (no lapis-core at", out.getvalue())

    def test_update_copies_from_core(self):
        self.tree.both("ipc/stats-updated-ok.json", OK, OK.replace(b"ok", b"newer"))
        code, out = self.tree.run("--update")
        self.assertEqual(code, 0, out)
        data = (self.tree.vendored / "ipc/stats-updated-ok.json").read_bytes()
        self.assertIn(b"newer", data)

    def test_core_dir_defaults(self):
        with mock.patch.dict(os.environ, {"LAPIS_CORE_DIR": "/x/core"}):
            self.assertEqual(fc.core_dir(None, "/r/repo"), Path("/x/core"))
            self.assertEqual(fc.core_dir("/given", "/r/repo"), Path("/given"))
        with mock.patch.dict(os.environ, {"LAPIS_CORE_DIR": ""}):
            self.assertEqual(fc.core_dir(None, "/r/repo"), Path("/r/lapis-core"))


if __name__ == "__main__":
    unittest.main()
