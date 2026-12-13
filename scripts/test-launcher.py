#!/usr/bin/env python3
"""Regression checks for CTest command discovery."""

import importlib.machinery
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

loader = importlib.machinery.SourceFileLoader("osmlin_test", str(Path(__file__).with_name("test")))
spec = importlib.util.spec_from_loader(loader.name, loader)
launcher = importlib.util.module_from_spec(spec)
import sys
sys.modules[loader.name] = launcher
loader.exec_module(launcher)


class WrapperDiscoveryTest(unittest.TestCase):
    def discover(self, command, labels):
        entry = {"name": "example", "command": command,
                 "properties": [{"name": "LABELS", "value": labels}]}
        with tempfile.TemporaryDirectory() as directory:
            build = Path(directory)
            (build / "CTestTestfile.cmake").touch()
            with patch.object(launcher.subprocess, "run") as run:
                run.return_value.stdout = json.dumps({"tests": [entry]})
                return launcher.registered_suites(build)[0].command

    def test_explicit_unwrap_preserves_fixed_arguments(self):
        self.assertEqual(self.discover(
            ["bash", "wrapper", "build", "--executable", "/test", "--suite", "help-gui"],
            ["qt-test", "launcher-unwrap"]), ["/test", "--suite", "help-gui"])

    def test_unlabeled_command_is_not_unwrapped(self):
        command = ["tool", "--executable", "/test"]
        self.assertEqual(self.discover(command, ["qt-test"]), command)

    def test_malformed_wrapper_is_rejected(self):
        for command in (["bash", "wrapper"], ["bash", "--executable"],
                        ["--executable", "/test", "--executable", "/other"]):
            with self.subTest(command=command), self.assertRaises(ValueError):
                self.discover(command, ["launcher-unwrap"])


if __name__ == "__main__":
    unittest.main()
