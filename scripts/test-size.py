#!/usr/bin/env python3
"""Integration tests for check-size.py using disposable Git repositories."""

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).with_name("check-size.py").resolve()


class SizeCheckTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.invalid")
        self.git("config", "user.name", "Test")
        (self.root / "scripts").mkdir()
        shutil.copy(SCRIPT, self.root / "scripts/check-size.py")
        self.write("src/large.cpp", "line\n" * 1001)
        self.write("src/move.cpp", "line\n" * 1001)
        self.write("qml/short.qml", "line\n")
        for number in range(21):
            self.write(f"tests/crowded/{number}.cpp", "line\n")
        self.git("add", ".")
        self.git("commit", "-qm", "base")
        self.base = self.git("rev-parse", "HEAD").stdout.strip()

    def git(self, *args):
        return subprocess.run(["git", *args], cwd=self.root, check=True,
                              text=True, capture_output=True)

    def write(self, name, content):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)

    def check_size(self, base=None):
        return subprocess.run(
            ["python3", "scripts/check-size.py", "--base", base or self.base],
            cwd=self.root, text=True, capture_output=True)

    def test_existing_shrink_rename_and_exclusions(self):
        self.write("src/large.cpp", "line\n" * 1000)
        self.git("mv", "src/move.cpp", "src/renamed.cpp")
        self.write("src/renamed.cpp", "line\n" * 1000)
        for number in range(1, 21):
            (self.root / f"tests/crowded/{number}.cpp").unlink()
        self.write("tests/fixtures/generated.cpp", "line\n" * 1500)
        result = self.check_size()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_staged_unstaged_untracked_and_directory_growth(self):
        self.write("src/large.cpp", "line\n" * 1002)
        self.git("add", "src/large.cpp")
        self.write("qml/short.qml", "line\n" * 801)
        self.write("tests/crowded/new.cpp", "line\n")
        self.write("src/new.h", "line\n" * 501)
        before = self.git("diff", "--cached", "--binary").stdout
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for path in ("src/large.cpp", "qml/short.qml", "src/new.h", "tests/crowded"):
            self.assertIn(path, result.stdout)
        self.assertEqual(before, self.git("diff", "--cached", "--binary").stdout)

    def test_existing_oversized_items_fail_without_growth(self):
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("src/large.cpp: 1001 -> 1001", result.stdout)
        self.assertIn("tests/crowded: 21 -> 21", result.stdout)
        self.write("src/large.cpp", "line\n" * 1002)
        self.git("add", "src/large.cpp")
        self.git("commit", "-qm", "oversized baseline")
        baseline = self.git("rev-parse", "HEAD").stdout.strip()
        self.write("src/large.cpp", "line\n" * 1001)
        result = self.check_size(baseline)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("src/large.cpp: 1002 -> 1001", result.stdout)

    def test_renamed_oversize_file_cannot_grow(self):
        self.git("mv", "src/move.cpp", "src/renamed.cpp")
        self.write("src/renamed.cpp", "line\n" * 1002)
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("src/renamed.cpp: 1001 -> 1002", result.stdout)

    def test_last_line_without_newline_counts(self):
        self.write("src/new.h", "line\n" * 500 + "last")
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("src/new.h: 0 -> 501", result.stdout)

    def test_bad_base_fails(self):
        self.assertEqual(self.check_size("not-a-real-commit").returncode, 2)

    def test_explicit_base_is_used_for_merged_pull_request(self):
        self.write("src/large.cpp", "line\n" * 1000)
        self.write("src/move.cpp", "line\n" * 1000)
        for number in range(1, 21):
            (self.root / f"tests/crowded/{number}.cpp").unlink()
        self.git("add", "-A")
        self.git("commit", "-qm", "target branch cleanup")
        target = self.git("rev-parse", "HEAD").stdout.strip()
        self.git("checkout", "-qb", "pull-request", self.base)
        self.write("qml/short.qml", "different\n")
        self.git("add", "qml/short.qml")
        self.git("commit", "-qm", "pull request change")
        self.git("merge", "-q", "--no-edit", target)
        result = self.check_size(target)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        result = self.check_size(self.base)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.write("src/large.cpp", "line\n" * 1003)
        result = self.check_size(target)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("src/large.cpp: 1000 -> 1003", result.stdout)

    def test_feature_local_tests_and_javascript(self):
        for path in ("features/help/tests/HelpTest.cpp", "features/help/view.js",
                     "qml/help/HelpCatalog.js", "tests/help/test.js", "src/help/rule.js"):
            self.write(path, "line\n" * (1001 if path.endswith(".cpp") else 801))
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for path in ("features/help/tests/HelpTest.cpp", "features/help/view.js",
                     "qml/help/HelpCatalog.js", "tests/help/test.js", "src/help/rule.js"):
            self.assertIn(path, result.stdout)
        self.write("features/help/data/fixture.js", "line\n" * 1000)
        self.assertNotIn("features/help/data/fixture.js", self.check_size().stdout)

    def test_binary_content_and_unusual_filename(self):
        path = self.root / "features/help/odd\nname.js"
        path.parent.mkdir(parents=True)
        path.write_bytes(b"a\x00b\n" * 800 + b"last")
        result = self.check_size()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("odd\nname.js: 0 -> 801", result.stdout)



if __name__ == "__main__":
    unittest.main()
