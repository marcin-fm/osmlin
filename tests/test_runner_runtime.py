#!/usr/bin/env python3
"""Regression checks for the test runner's private runtime cleanup."""

import errno
import importlib.machinery
import importlib.util
from pathlib import Path
import sys
import unittest
from types import SimpleNamespace
from unittest.mock import patch

script = Path(__file__).resolve().parents[1] / "scripts" / "test"
loader = importlib.machinery.SourceFileLoader("osmlin_test_runner", str(script))
spec = importlib.util.spec_from_loader(loader.name, loader)
runner = importlib.util.module_from_spec(spec)
sys.modules[loader.name] = runner
loader.exec_module(runner)


class RuntimeCleanupTest(unittest.TestCase):
    def test_shared_qml_cache_does_not_share_application_state(self):
        import tempfile
        with tempfile.TemporaryDirectory() as parent:
            root = Path(parent)
            cache = root / "qml-cache"
            cache.mkdir()
            one = runner.private_environment(root / "one", root / "runtime-one", cache)
            two = runner.private_environment(root / "two", root / "runtime-two", cache)
            self.assertEqual(one["QML_DISK_CACHE_PATH"], str(cache))
            self.assertEqual(two["QML_DISK_CACHE_PATH"], str(cache))
            for key in ("HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME",
                        "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "OSMLIN_TEST_SCREENSHOTS"):
                self.assertNotEqual(one[key], two[key], key)

    def test_retries_disconnected_portal(self):
        remove = runner.shutil.rmtree
        calls = []

        def transient(path):
            calls.append(path)
            if len(calls) <= 2:
                raise OSError((errno.ECONNABORTED, errno.ENOTCONN)[len(calls) - 1],
                              "portal disconnected", str(Path(path) / "doc"))
            remove(path)

        with patch.object(runner.shutil, "rmtree", side_effect=transient), \
             patch.object(runner.time, "sleep"):
            with runner.private_runtime() as runtime:
                (runtime / "fixture").write_text("data")
        self.assertEqual(len(calls), 3)
        self.assertFalse(runtime.exists())

    def test_does_not_hide_unrelated_cleanup_error(self):
        with runner.private_runtime() as runtime:
            pass
        with patch.object(runner.shutil, "rmtree", side_effect=OSError(errno.EACCES, "denied")):
            with self.assertRaises(PermissionError):
                with runner.private_runtime() as failed_runtime:
                    pass
        runner.shutil.rmtree(failed_runtime)

    def test_times_out_persistent_disconnect(self):
        def disconnected(path):
            raise OSError(errno.ECONNABORTED, "disconnected", str(Path(path) / "doc"))
        with patch.object(runner.shutil, "rmtree", side_effect=disconnected), \
             patch.object(runner.time, "monotonic", side_effect=[0, 6]):
            with self.assertRaises(OSError) as caught:
                with runner.private_runtime() as runtime:
                    pass
        self.assertEqual(caught.exception.errno, errno.ECONNABORTED)
        runner.shutil.rmtree(runtime)

    def test_portal_permission_race_retries_but_other_paths_fail(self):
        remove = runner.shutil.rmtree
        calls = []
        def transient(path):
            calls.append(path)
            if len(calls) == 1:
                raise OSError(errno.EPERM, "portal", str(Path(path) / "doc" / "by-app"))
            remove(path)
        with patch.object(runner.shutil, "rmtree", side_effect=transient), \
             patch.object(runner.time, "sleep"):
            with runner.private_runtime():
                pass
        self.assertEqual(len(calls), 2)
        def unrelated(path):
            raise OSError(errno.EPERM, "unrelated", str(Path(path) / "other"))
        with patch.object(runner.shutil, "rmtree", side_effect=unrelated):
            with self.assertRaises(PermissionError):
                with runner.private_runtime() as runtime:
                    pass
        remove(runtime)

    def test_portal_mount_change_retries(self):
        remove = runner.shutil.rmtree
        calls = []
        def mount_change(path):
            calls.append(path)
            if len(calls) == 1:
                error = OSError("Cannot call rmtree on a symbolic link")
                error.filename = str(Path(path) / "doc")
                raise error
            remove(path)
        with patch.object(runner.shutil, "rmtree", side_effect=mount_change), \
             patch.object(runner.time, "sleep"):
            with runner.private_runtime():
                pass
        self.assertEqual(len(calls), 2)


class BatchTest(unittest.TestCase):
    def test_partition_preserves_order_and_inventory(self):
        suite = SimpleNamespace(name="map", labels={"gui"})
        cases = [SimpleNamespace(suite=suite, feature="map", function=f"f{i}", selector=f"f{i}")
                 for i in range(11)]
        batches = runner.groups(cases, "serial", 4)
        self.assertEqual([len(batch) for batch in batches], [4, 4, 3])
        self.assertEqual([case.selector for batch in batches for case in batch],
                         [case.selector for case in cases])
        self.assertEqual(runner.groups(cases, "reverse", 4), list(reversed(batches)))
        self.assertEqual(len(runner.groups(cases, "isolated", 4)), 11)

    def test_only_reviewed_pair_overlaps(self):
        suite = SimpleNamespace(name="map", labels={"gui"})
        names = ["first", *runner.REVIEWED_PAIRS[0], "last", *sorted(runner.AUDIO_CASES)]
        cases = [SimpleNamespace(suite=suite, feature="map", function=name, selector=name)
                 for name in names]
        batches = runner.groups(cases, "serial", 4, True)
        waves = runner.schedule_batches(batches, True)
        paired = [wave for wave in waves if len(wave) == 2]
        self.assertEqual(len(paired), 1)
        self.assertEqual({batch[0].selector for batch in paired[0]}, set(runner.REVIEWED_PAIRS[0]))
        self.assertEqual(sorted(case.selector for wave in waves for batch in wave for case in batch),
                         sorted(names))
        self.assertTrue(all(len(wave) == 1 for wave in runner.schedule_batches(batches, False)))
        audio_batches = [batch for batch in batches if batch[0].function in runner.AUDIO_CASES]
        self.assertEqual({case.function for batch in audio_batches for case in batch}, runner.AUDIO_CASES)
        self.assertTrue(all(case.function in runner.AUDIO_CASES for batch in audio_batches for case in batch))


if __name__ == "__main__":
    unittest.main()
