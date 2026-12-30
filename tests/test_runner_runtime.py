#!/usr/bin/env python3
"""Regression checks for the test runner's private runtime cleanup."""

import errno
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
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
    def test_registered_map_launcher_unwraps_only_declared_qt_executable(self):
        wrapper = [
            runner.shutil.which("bash") or "bash",
            str(runner.SCRIPTS / "test-audio-headless.sh"), str(Path("/build").resolve()),
            "--executable", str((Path("/build") / "osmlin-map-test").resolve()),
        ]
        result = SimpleNamespace(stdout=json.dumps({"tests": [{
            "name": "map-view",
            "properties": [{"name": "LABELS", "value": ["gui", "qt-test", "launcher-unwrap"]}],
            "command": wrapper,
        }]}))
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run", return_value=result):
            suites = runner.registered_suites(Path("/build"))
        self.assertEqual(suites[0].command, ["/build/osmlin-map-test"])

    def test_registered_map_launcher_rejects_substituted_wrapper(self):
        command = [
            "bash", "/tmp/substitute.sh", "/build", "--executable",
            "/build/osmlin-map-test",
        ]
        result = SimpleNamespace(stdout=json.dumps({"tests": [{
            "name": "map-view",
            "properties": [{"name": "LABELS", "value": ["launcher-unwrap"]}],
            "command": command,
        }]}))
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run", return_value=result):
            with self.assertRaisesRegex(ValueError, "malformed map GUI launcher"):
                runner.registered_suites(Path("/build"))

    def test_registered_map_launcher_rejects_extra_reordered_and_duplicate_executable_args(self):
        canonical = [
            runner.shutil.which("bash") or "bash",
            str(runner.SCRIPTS / "test-audio-headless.sh"), str(Path("/build").resolve()),
            "--executable", str((Path("/build") / "osmlin-map-test").resolve()),
        ]
        malformed = (
            [*canonical, "--extra", "ignored"],
            [*canonical[:4], "--suite", "map-view", canonical[4]],
            [*canonical, "--executable", "/other/map-test"],
            [*canonical[:4], "--executable"],
        )
        for command in malformed:
            result = SimpleNamespace(stdout=json.dumps({"tests": [{
                "name": "map-view",
                "properties": [{"name": "LABELS", "value": ["launcher-unwrap"]}],
                "command": command,
            }]}))
            with self.subTest(command=command), \
                 patch.object(runner.Path, "is_file", return_value=True), \
                 patch.object(runner.subprocess, "run", return_value=result):
                with self.assertRaisesRegex(ValueError, "malformed map GUI launcher"):
                    runner.registered_suites(Path("/build"))

    def test_registered_named_map_launcher_requires_exact_suite_and_argument_order(self):
        canonical = [
            runner.shutil.which("bash") or "bash",
            str(runner.SCRIPTS / "test-audio-headless.sh"), str(Path("/build").resolve()),
            "--executable", str((Path("/build") / "osmlin-map-test").resolve()),
            "--suite", "route-planner-publication",
        ]
        malformed = (
            [*canonical[:-2], "--suite", "wrong-suite"],
            [*canonical, "--suite", "route-planner-publication"],
            [*canonical[:5], "--extra", "arg", *canonical[5:]],
        )
        for command in malformed:
            result = SimpleNamespace(stdout=json.dumps({"tests": [{
                "name": "route-planner-publication",
                "properties": [{"name": "LABELS", "value": ["launcher-unwrap"]}],
                "command": command,
            }]}))
            with self.subTest(command=command), \
                 patch.object(runner.Path, "is_file", return_value=True), \
                 patch.object(runner.subprocess, "run", return_value=result):
                with self.assertRaisesRegex(ValueError, "malformed map GUI launcher"):
                    runner.registered_suites(Path("/build"))

        result = SimpleNamespace(stdout=json.dumps({"tests": [{
            "name": "route-planner-publication",
            "properties": [{"name": "LABELS", "value": ["launcher-unwrap"]}],
            "command": canonical,
        }]}))
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run", return_value=result):
            suites = runner.registered_suites(Path("/build"))
        self.assertEqual(
            suites[0].command,
            ["/build/osmlin-map-test", "--suite", "route-planner-publication"],
        )

    def test_map_suite_registration_guard_detects_missing_registration_and_allows_other_suites(self):
        map_suite = runner.Suite(
            "map-view", ["map-view-test"],
            {"gui", "qt-test", "launcher-unwrap"},
        )
        unrelated = runner.Suite("other-suite", ["other-test"], {"qt-test", "gui"})
        factories = "map-view\nroute-planner-publication\n".splitlines()
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(
                 runner.subprocess, "run",
                 return_value=SimpleNamespace(stdout="\n".join(factories) + "\n"),
             ) as run:
            with self.assertRaisesRegex(
                ValueError, "unregistered map GUI suites"
            ):
                runner.validate_map_suite_registration([map_suite, unrelated])
            run.assert_called_once_with(
                ["map-view-test", "--list-suites"], text=True, capture_output=True, check=True,
            )

        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(
                 runner.subprocess, "run",
                 return_value=SimpleNamespace(stdout="\n".join(factories) + "\n"),
             ):
                runner.validate_map_suite_registration([
                    map_suite, unrelated,
                    runner.Suite("route-planner-publication", ["map-view-test", "--suite",
                                 "route-planner-publication"],
                             {"qt-test", "gui", "launcher-unwrap"}),
                ])

    def test_map_suite_registration_guard_rejects_named_registration_without_factory(self):
        map_suite = runner.Suite(
            "map-view", ["map-view-test"], {"gui", "qt-test", "launcher-unwrap"},
        )
        named = runner.Suite(
            "route-planner-publication",
            ["map-view-test", "--suite", "route-planner-publication"],
            {"gui", "qt-test", "launcher-unwrap"},
        )
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(
                 runner.subprocess, "run",
                 return_value=SimpleNamespace(stdout="map-view\nanother-factory\n"),
             ):
            with self.assertRaisesRegex(ValueError, "not a map GUI suite"):
                runner.validate_map_suite_registration([map_suite, named])

    def test_map_suite_registration_guard_rejects_malformed_or_omitted_named_rows(self):
        map_suite = runner.Suite(
            "map-view", ["map-view-test"], {"qt-test", "gui", "launcher-unwrap"},
        )
        factories = "map-view\nroute-planner-publication\n".splitlines()
        malformed = (
            runner.Suite("route-planner-publication", ["other-test", "--suite",
                         "route-planner-publication"], {"qt-test", "gui", "launcher-unwrap"}),
            runner.Suite("route-planner-publication", ["map-view-test", "--suite", "wrong-name"],
                         {"qt-test", "gui", "launcher-unwrap"}),
            runner.Suite("route-planner-publication", ["map-view-test", "--suite",
                         "route-planner-publication"], {"qt-test", "gui"}),
        )
        for row in malformed:
            with self.subTest(row=row), \
                 patch.object(runner.Path, "is_file", return_value=True), \
                 patch.object(runner.subprocess, "run",
                              return_value=SimpleNamespace(stdout="\n".join(factories) + "\n")):
                with self.assertRaises(ValueError):
                    runner.validate_map_suite_registration([map_suite, row])

        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run",
                          return_value=SimpleNamespace(stdout="\n".join(factories) + "\n")):
            with self.assertRaisesRegex(ValueError, "unregistered map GUI suites"):
                runner.validate_map_suite_registration([map_suite])

        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run",
                          return_value=SimpleNamespace(stdout="\n".join(factories) + "\n")):
            with self.assertRaisesRegex(ValueError, "not a map GUI suite"):
                runner.validate_map_suite_registration([
                    map_suite,
                    runner.Suite("unrelated", ["other-test"], {"qt-test", "launcher-unwrap"}),
                ])

        with patch.object(runner.Path, "is_file", return_value=True):
            with self.assertRaisesRegex(ValueError, "map-view has duplicate"):
                runner.validate_map_suite_registration(
                    [map_suite, map_suite], Path("built/osmlin-map-test")
                )

    def test_map_suite_registration_guard_rejects_duplicate_named_ctest_rows(self):
        map_suite = runner.Suite(
            "map-view", ["map-view-test"], {"qt-test", "gui", "launcher-unwrap"},
        )
        row = runner.Suite("route-planner-publication", ["map-view-test", "--suite",
                         "route-planner-publication"], {"qt-test", "gui", "launcher-unwrap"})
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run",
                          return_value=SimpleNamespace(
                              stdout="map-view\nroute-planner-publication\n")):
            with self.assertRaisesRegex(ValueError, "duplicate CTest registrations"):
                runner.validate_map_suite_registration([map_suite, row, row])

    def test_map_suite_registration_guard_allows_registered_partial_build_without_binary(self):
        map_suite = runner.Suite(
            "map-view", ["/not/built/osmlin-map-test"],
            {"gui", "qt-test", "launcher-unwrap"},
        )
        unrelated = runner.Suite("poi-filter-rules", ["/built/poi-filter-test"], {"qt-test"})
        with patch.object(runner.Path, "is_file", return_value=False), \
             patch.object(runner.subprocess, "run") as run:
            runner.validate_map_suite_registration([map_suite, unrelated])
        run.assert_not_called()

    def test_map_suite_registration_guard_rejects_missing_map_registration_when_binary_exists(self):
        unrelated = runner.Suite("poi-filter-rules", ["/built/poi-filter-test"], {"qt-test"})
        with patch.object(runner.Path, "is_file", return_value=True):
            with self.assertRaisesRegex(ValueError, "map-view is missing"):
                runner.validate_map_suite_registration(
                    [unrelated], Path("/built/osmlin-map-test")
                )

    def test_map_suite_registration_guard_allows_unconfigured_partial_build(self):
        unrelated = runner.Suite("poi-filter-rules", ["/built/poi-filter-test"], {"qt-test"})
        with patch.object(runner.Path, "is_file", return_value=False):
            runner.validate_map_suite_registration(
                [unrelated], Path("/not/built/osmlin-map-test")
            )

    def test_map_suite_registration_guard_rejects_empty_map_command(self):
        map_suite = runner.Suite("map-view", [], {"gui", "qt-test", "launcher-unwrap"})
        with self.assertRaisesRegex(ValueError, "map-view has an empty CTest command"):
            runner.validate_map_suite_registration([map_suite])

    def test_map_suite_registration_guard_surfaces_probe_stderr(self):
        map_suite = runner.Suite(
            "map-view", [__file__],
            {"gui", "qt-test", "launcher-unwrap"},
        )
        failure = runner.subprocess.CalledProcessError(
            1, [__file__, "--list-suites"], stderr="map test runtime unavailable",
        )
        with patch.object(runner.Path, "is_file", return_value=True), \
             patch.object(runner.subprocess, "run", side_effect=failure):
            with self.assertRaisesRegex(
                ValueError, "could not list map GUI suites.*map test runtime unavailable"
            ):
                runner.validate_map_suite_registration([map_suite])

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


class FixturePreflightTest(unittest.TestCase):
    def test_launcher_map_is_required_only_for_its_selection(self):
        suite = runner.Suite("map-view", ["map-test"], {"gui", "qt-test"})
        profiles = runner.Suite("profiles-gui", ["map-test"], {"gui", "qt-test"})
        drawer = runner.Case(suite, "settings", "opensProfilesAndLauncherActions")
        desktop = runner.Case(profiles, "settings", "switchesDesktopProfileMenu")
        compact = runner.Case(profiles, "settings", "configuresCompactMapAndDirections")
        launcher = runner.Case(profiles, "settings", "restoresLauncherProfileChoice")
        selections = (("case", compact.selector), ("case", launcher.selector), ("feature", "settings"))
        other = runner.Case(suite, "settings", "ordinary")
        cases = [drawer, desktop, compact, launcher, other]
        with tempfile.TemporaryDirectory() as parent, \
             patch.object(runner.shutil, "which", return_value="/usr/bin/tool"):
            build = Path(parent)
            args = SimpleNamespace(build_dir=build, allow_no_oauth=False, mode="case")
            fixture = (build / "native/resources/test-resources/routing"
                       / "Routing_test_114_riga_urban_trunk_link.obf")
            for mode, value in selections:
                with self.subTest(mode=mode):
                    selected = runner.select(cases, mode, value)
                    with self.assertRaisesRegex(ValueError, "required launcher map fixture"):
                        runner.preflight(selected, args)
            for case in (drawer, desktop, other):
                runner.preflight(runner.select(cases, "case", case.selector), args)
            fixture.parent.mkdir(parents=True)
            fixture.write_text("fixture")
            for mode, value in selections:
                runner.preflight(runner.select(cases, mode, value), args)
            with patch.object(runner.os, "access", return_value=False):
                with self.assertRaisesRegex(ValueError, "required launcher map fixture"):
                    runner.preflight([launcher], args)


class BatchTest(unittest.TestCase):
    def test_unmanaged_palette_cases_partition_only_for_explicit_preview(self):
        suite = runner.Suite("map-view", ["map-test"], {"gui", "qt-test"})
        names = ["visual", "effectiveAppTheme", "missingBreezeScheme",
                 "nativePaletteFallback", "otherVisual"]
        cases = [runner.Case(suite, "map", name) for name in names]
        with patch.dict(os.environ, {"OSMLIN_BREEZE_PREVIEW": ""}):
            self.assertEqual(runner.groups(cases, "serial"), [cases])
        with patch.dict(os.environ, {"OSMLIN_BREEZE_PREVIEW": "light"}):
            batches = runner.groups(runner.select(cases, "feature", "map"), "serial")
            self.assertEqual([[case.selector for case in batch] for batch in batches],
                             [["visual", "otherVisual"], names[1:4]])
            for name in names[1:4]:
                self.assertEqual(runner.groups(runner.select(cases, "case", name), "serial"),
                                 [[next(case for case in cases if case.selector == name)]])

    def test_appearance_fixtures_are_isolated_without_losing_rows(self):
        suite = runner.Suite("map-view", ["map-test"], {"gui", "qt-test"})
        names = ["ordinary", "previewAppTheme:light", "portalAppTheme",
                 "previewAppTheme:dark", "other"]
        cases = [runner.Case(suite, "map", name) for name in names]
        for order in ("serial", "reverse", "isolated"):
            for size in (None, 2):
                batches = runner.groups(cases, order, size)
                self.assertCountEqual([c.selector for batch in batches for c in batch], names)
                self.assertTrue(all(len(batch) == 1 for batch in batches
                                    if batch[0].function in (runner.PREVIEW_CASE, runner.PORTAL_CASE)))
        for selector in ("previewAppTheme", "portalAppTheme"):
            selected = runner.select(cases, "case", selector)
            self.assertTrue(all(len(batch) == 1 for batch in runner.groups(selected, "serial")))
        self.assertCountEqual(runner.select(cases, "feature", "map"), cases)

    def test_appearance_environment_and_private_bus(self):
        suite = runner.Suite("map-view", ["map-test"], {"gui", "qt-test"})
        with tempfile.TemporaryDirectory() as parent:
            root = Path(parent)
            for index, (name, preview, expected_preview, expected_mock) in enumerate((
                ("previewAppTheme", "", "dark", None),
                ("previewAppTheme", "light", "light", None),
                ("previewAppTheme", "dark", "dark", None),
                ("portalAppTheme", "light", None, "1"),
                ("ordinary", "light", "light", None),
                ("effectiveAppTheme", "light", None, None),
                ("missingBreezeScheme", "light", None, None),
                ("nativePaletteFallback", "light", None, None),
            )):
                case = runner.Case(suite, "map", name)
                with self.subTest(name=name, preview=preview), \
                     patch.dict(os.environ, {"OSMLIN_BREEZE_PREVIEW": preview,
                                             "OSMLIN_TEST_MOCK_SCHEME_PORTAL": "outside"}), \
                     patch.object(runner.subprocess, "run", return_value=SimpleNamespace(returncode=0)) as run, \
                     patch.object(runner, "qt_results", return_value=({}, True)):
                    runner.run_batch_with_runtime(root, root / str(index), [case], False, root)
                    command = run.call_args.args[0]
                    env = run.call_args.kwargs["env"]
                    self.assertEqual(env.get("OSMLIN_BREEZE_PREVIEW"), expected_preview)
                    self.assertEqual(env.get("OSMLIN_TEST_MOCK_SCHEME_PORTAL"), expected_mock)
                    self.assertEqual(command[:2], ["dbus-run-session", "--"])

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

    def test_parallel_gui_batches_preserve_partitions_and_exclusive_barriers(self):
        labels = {"qt-test", "gui", "launcher-unwrap"}
        suite = runner.Suite("map-view", [], labels)
        cases = [runner.Case(suite, "tracks", selector)
                 for selector in sorted(runner.PARALLEL_GUI_ROWS[("map-view", "tracks")])]
        for order in ("serial", "reverse", "isolated"):
            batches = runner.groups(cases, order, 2)
            for other, selector in (
                (runner.Suite("unknown", [], labels), cases[0].selector),
                (runner.Suite(suite.name, [], labels - {"launcher-unwrap"}), cases[0].selector),
                (runner.Suite(suite.name, [], labels | {"audio"}), cases[0].selector),
                (suite, runner.RESTART_CASE),
                (suite, "adjustsScreenControlWithTouch:row"),
                (suite, "orientsMapWithTouchAndBearing"),
                (suite, sorted(runner.AUDIO_CASES)[0]),
            ):
                exclusive = [runner.Case(other, "tracks", selector)]
                plan = batches[:2] + [exclusive] + batches[2:]
                self.assertEqual(runner.schedule_batches(plan, False, True),
                                 [batches[:2], [exclusive], batches[2:]])
                self.assertEqual(runner.schedule_batches(plan, False), [[b] for b in plan])

    def test_parallel_gui_checks_all_rows_before_overlapping_a_batch(self):
        for name, feature, allowed, exclusive in (
            ("map-view", "map", "switchesMapAppearanceWithTouch", runner.PORTAL_CASE),
            ("map-view", "map", "readsGeoTiffElevation", "newMapTest"),
            ("map-view", "tracks", "selectsSlopeWithTouch:fixed", "selectsSlopeWithTouch:new"),
            ("media-gui", "media", "placeActionsHeldGesture:drag-idle-open", "recordsAudioNoteWithTouch"),
            ("media-gui", "media", "placeActionsHeldGesture:drag-idle-open", "placeActionsHeldGesture:new"),
        ):
            suite = runner.Suite(name, [], {"gui", "qt-test", "launcher-unwrap"})
            batch = [runner.Case(suite, feature, allowed)]
            self.assertTrue(runner.independent_gui_batch(batch))
            self.assertFalse(runner.independent_gui_batch(batch + [runner.Case(suite, feature, exclusive)]))
        suite = runner.Suite("map-view", [], {"gui", "qt-test", "launcher-unwrap"})
        for feature in ("map", "unknown"):
            self.assertFalse(runner.independent_gui_batch([runner.Case(suite, feature, "rendersSlopeGradient")]))

    def test_parallel_workers_keep_private_paths_and_audit_worker_errors(self):
        suite = runner.Suite("media-gui", [], {"gui", "qt-test", "launcher-unwrap"})
        cases = [runner.Case(suite, "media", f"placeActionsHeldGesture:{tag}")
                 for tag in ("drag-idle-open", "drag-move-open", "drag-idle-dismissed")]
        rendezvous = threading.Barrier(2, timeout=5)
        paths = {}

        def fake_batch(build, directory, batch, allow_skip, runtime, cache, extra_env):
            env = runner.private_environment(directory, runtime, cache)
            env.update(extra_env)
            name = batch[0].selector
            paths[name] = (env["HOME"], env["XDG_RUNTIME_DIR"], env["XDG_CACHE_HOME"], env["TMPDIR"])
            self.assertTrue(Path(env["TMPDIR"]).is_dir())
            self.assertEqual(env["LP_NUM_THREADS"], "1")
            self.assertEqual(env["OMP_NUM_THREADS"], "1")
            if name != cases[2].selector:
                rendezvous.wait()
            if name == cases[1].selector:
                raise OSError("worker failed")
            return {"ok": True, "selected": [name], "results": {name: {"status": "pass"}},
                    "wall_seconds": 1, "suite": suite.name, "report_error": None}

        with tempfile.TemporaryDirectory() as root, \
             patch.dict(os.environ, {"QML_DISK_CACHE_PATH": ""}), \
             patch.object(sys, "argv", [str(script), "--build-dir", root, "--batch-size", "1",
                                        "--parallel-gui-batches", "suite", suite.name]), \
             patch.object(runner, "registered_suites", return_value=[suite]), \
             patch.object(runner, "discover", return_value=cases), \
             patch.object(runner, "preflight"), \
             patch.object(runner, "run_batch_with_runtime", side_effect=fake_batch):
            self.assertEqual(runner.main(), 1)
            audit = json.loads(next(Path(root).glob("test-artifacts/suite-*/audit.json")).read_text())
            self.assertEqual([r["selected"] for r in audit["runs"]], [[c.selector] for c in cases])
            self.assertEqual(audit["outcomes"], {"pass": 2})
            self.assertEqual(audit["missing"], 1)
            self.assertIn("OSError: worker failed", audit["runs"][1]["report_error"])
            self.assertFalse(audit["runs"][1]["ok"])
            self.assertTrue(all(not Path(p[-1]).exists() for p in paths.values()))
            for column in zip(*paths.values()):
                self.assertEqual(len(set(column)), 3)


class SuiteSelectionTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.build = Path(self.temporary.name)
        (self.build / "CTestTestfile.cmake").write_text(
            'add_test(selected "' + str(self.build / "selected") + '")\n'
            'set_tests_properties(selected PROPERTIES LABELS "unit;feature:sample;qt-test")\n'
            'add_test(unrelated "' + str(self.build / "unrelated") + '")\n'
            'set_tests_properties(unrelated PROPERTIES LABELS "qt-test")\n'
            'add_test(not-qt "' + str(self.build / "unrelated") + '")\n'
        )
        self.executable = self.build / "selected"
        self.executable.write_text("""#!/usr/bin/env python3
import os
import sys
if '-datatags' in sys.argv:
    print('SampleTest example first')
    print('SampleTest example second')
else:
    path = sys.argv[sys.argv.index('-o') + 1].removesuffix(',xml')
    tags = ['first'] if os.environ.get('OMIT_ROW') else ['first', 'second']
    outcomes = ''.join('<Incident type="pass"><DataTag>' + tag + '</DataTag></Incident>'
                       for tag in tags)
    open(path, 'w').write('<TestCase><TestFunction name="example"><Duration msecs="1"/>'
                          + outcomes + '</TestFunction></TestCase>')
""")
        self.executable.chmod(0o755)

    def launch(self, *args, env=None):
        return subprocess.run([sys.executable, str(script), "--build-dir", str(self.build), *args],
                              text=True, capture_output=True, env=env)

    def test_parallel_gui_batches_require_bounded_private_workers(self):
        for extra in ([], ["--batch-size", "5"], ["--batch-size", "4", "--parallel-reviewed"],
                      ["--batch-size", "4", "--shared-qml-cache"]):
            self.assertEqual(self.launch("--parallel-gui-batches", *extra,
                                         "suite", "selected").returncode, 2)
        result = self.launch("--parallel-gui-batches", "--batch-size", "4", "suite", "selected",
                             env={**os.environ, "QML_DISK_CACHE_PATH": "/outside"})
        self.assertIn("requires private QML caches", result.stderr)

    def test_selected_suite_ignores_missing_unrelated_binaries_and_audits_rows(self):
        result = self.launch("suite", "selected")
        self.assertEqual(result.returncode, 0, result.stderr)
        audit_path = next((self.build / "test-artifacts").glob("suite-*/audit.json"))
        audit = json.loads(audit_path.read_text())
        self.assertEqual(audit["selected"], 2)
        self.assertEqual(audit["outcomes"], {"pass": 2})
        self.assertEqual(audit["missing"], 0)
        self.assertEqual(set(audit["runs"][0]["results"]), {"example:first", "example:second"})
        self.assertNotEqual(self.launch("list").returncode, 0)

    def test_missing_selected_and_unknown_or_non_qt_suite_fail(self):
        self.executable.unlink()
        result = self.launch("suite", "selected")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("executable missing", result.stderr)
        self.assertNotEqual(self.launch("suite", "unknown").returncode, 0)
        self.assertNotEqual(self.launch("suite", "not-qt").returncode, 0)

    def test_missing_data_row_fails_audit(self):
        result = self.launch("suite", "selected", env={**os.environ, "OMIT_ROW": "1"})
        self.assertNotEqual(result.returncode, 0)
        audit_path = next((self.build / "test-artifacts").glob("suite-*/audit.json"))
        audit = json.loads(audit_path.read_text())
        self.assertEqual(audit["selected"], 2)
        self.assertEqual(audit["outcomes"], {"pass": 1})
        self.assertEqual(audit["missing"], 1)

    def test_direct_suite_mode_runs_map_registration_guard(self):
        guard = self.build / "guard-called"
        map_test = self.build / "osmlin-map-test"
        map_test.write_text(
            "#!/usr/bin/env python3\n"
            "import sys\n"
            "if '--list-suites' in sys.argv:\n"
            f"    open({str(guard)!r}, 'w').write('called')\n"
            "    print('selected')\n"
            "    raise SystemExit(0)\n"
            "if '-datatags' in sys.argv:\n"
            "    print('SampleTest example first')\n"
            "    print('SampleTest example second')\n"
            "    raise SystemExit(0)\n"
            "path = sys.argv[sys.argv.index('-o') + 1].removesuffix(',xml')\n"
            "open(path, 'w').write('<TestCase><TestFunction name=\"example\"><Duration msecs=\"1\"/>'\n"
            "    '<Incident type=\"pass\"><DataTag>first</DataTag></Incident>'\n"
            "    '<Incident type=\"pass\"><DataTag>second</DataTag></Incident>'\n"
            "    '</TestFunction></TestCase>')\n"
        )
        map_test.chmod(0o755)
        ctest_file = self.build / "CTestTestfile.cmake"
        ctest_file.write_text(
            f'add_test(map-view \"bash\" \"{runner.SCRIPTS / "test-audio-headless.sh"}\" '
            f'\"{self.build}\" --executable \"{map_test}\")\n'
            f'set_tests_properties(map-view PROPERTIES LABELS \"qt-test;launcher-unwrap\")\n'
            f'add_test(selected \"bash\" \"{runner.SCRIPTS / "test-audio-headless.sh"}\" '
            f'\"{self.build}\" --executable \"{map_test}\" --suite selected)\n'
            'set_tests_properties(selected PROPERTIES LABELS \"qt-test;launcher-unwrap\")\n'
        )
        result = self.launch("suite", "selected")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(guard.exists())

    def test_non_qt_selection_dispatches_to_named_ctest_entry(self):
        suite = runner.Suite("launcher-check", ["ctest-helper"], {"feature:tests"})
        case = runner.Case(suite, "tests", "launcher-check")
        with tempfile.TemporaryDirectory() as parent:
            directory = Path(parent)
            runtime = directory / "runtime"
            runtime.mkdir(mode=0o700)
            batch = directory / "batch"

            def complete_ctest(command, **kwargs):
                xml = Path(command[command.index("--output-junit") + 1])
                xml.write_text(
                    '<testsuite><testcase name="launcher-check" status="run"/></testsuite>'
                )
                return SimpleNamespace(returncode=0)

            with patch.object(runner.subprocess, "run", side_effect=complete_ctest) as run:
                result = runner.run_batch_with_runtime(
                    directory, batch, [case], False, runtime,
                )
        self.assertTrue(result["ok"])
        command = run.call_args.args[0]
        self.assertEqual(command[:3], ["ctest", "--test-dir", str(directory)])
        self.assertEqual(command[-2:], ["-R", "^launcher\\-check$"])

    def test_launcher_unwrap_requires_explicit_labeled_marker(self):
        def discover(command, labels):
            entry = {"name": "example", "command": command,
                     "properties": [{"name": "LABELS", "value": labels}]}
            with tempfile.TemporaryDirectory() as parent:
                build = Path(parent)
                (build / "CTestTestfile.cmake").touch()
                with patch.object(runner.subprocess, "run") as run:
                    run.return_value.stdout = json.dumps({"tests": [entry]})
                    return runner.registered_suites(build)[0].command

        with self.assertRaisesRegex(ValueError, "malformed map GUI launcher"):
            discover(
                ["bash", "wrapper", "build", "--executable", "/test", "--suite", "help-gui"],
                ["qt-test", "launcher-unwrap"],
            )
        command = ["tool", "--executable", "/test"]
        self.assertEqual(discover(command, ["qt-test"]), command)

    def test_malformed_labeled_launcher_wrapper_is_rejected(self):
        for command in (["bash", "wrapper"], ["bash", "--executable"],
                        ["--executable", "/test", "--executable", "/other"]):
            with self.subTest(command=command), tempfile.TemporaryDirectory() as parent:
                build = Path(parent)
                (build / "CTestTestfile.cmake").touch()
                entry = {"name": "example", "command": command,
                         "properties": [{"name": "LABELS", "value": ["launcher-unwrap"]}]}
                with patch.object(runner.subprocess, "run") as run:
                    run.return_value.stdout = json.dumps({"tests": [entry]})
                    with self.assertRaises(ValueError):
                        runner.registered_suites(build)

    def test_map_view_preserves_ownership_validation_and_feature_batches(self):
        sources = self.build / "tests" / "mapview"
        first = sources / "first"
        second = sources / "second"
        first.mkdir(parents=True)
        second.mkdir()
        (first / "FirstTests.cpp").write_text("void MapScenariosTest::example() {}\n")
        (second / "SecondTests.cpp").write_text("void StartupSearchScenariosTest::other() {}\n")
        executable = self.build / "map-inventory"
        executable.write_text("#!/bin/sh\nprintf 'SampleTest example first\\nSampleTest example second\\nSampleTest other\\n'\n")
        executable.chmod(0o755)
        suite = runner.Suite("map-view", [str(executable)], {"gui", "qt-test"})
        with patch.object(runner, "ROOT", self.build):
            cases = runner.discover([suite], os.environ.copy())
            self.assertEqual([(case.feature, case.selector) for case in cases],
                             [("first", "example:first"), ("first", "example:second"),
                              ("second", "other")])
            self.assertEqual([[case.selector for case in batch] for batch in runner.groups(cases, "serial")],
                             [["example:first", "example:second"], ["other"]])
            (second / "SecondTests.cpp").write_text("void StartupSearchScenariosTest::example() {}\n")
            with self.assertRaisesRegex(ValueError, "multiple GUI feature owners"):
                runner.discover([suite], os.environ.copy())
            (second / "SecondTests.cpp").write_text("")
            with self.assertRaisesRegex(ValueError, "GUI ownership differs"):
                runner.discover([suite], os.environ.copy())

    def test_feature_discovery_limits_suites_but_validates_all_map_owners(self):
        sources = self.build / "tests" / "mapview"
        for feature, function in (("first", "example"), ("second", "other")):
            directory = sources / feature
            directory.mkdir(parents=True)
            (directory / "FeatureTests.cpp").write_text(f"void MapViewTest::{function}() {{}}\n")
        suites = [
            runner.Suite("map-view", ["map"], {"qt-test", "launcher-unwrap"}),
            runner.Suite("matching", ["matching"], {"qt-test", "feature:first"}),
            runner.Suite("plain", ["plain"], {"feature:first"}),
            runner.Suite("unrelated", ["unrelated"], {"qt-test", "feature:second"}),
            runner.Suite("unlabeled", ["unlabeled"], {"qt-test"}),
        ]
        inventories = {"map": "MapTest example\nMapTest other\n",
                       "matching": "FeatureTest matched\n",
                       "unrelated": "FeatureTest unrelated\n",
                       "unlabeled": "FeatureTest unlabeled\n"}
        invoked = []

        def inventory(command, **kwargs):
            invoked.append(command[0])
            return SimpleNamespace(stdout=inventories[command[0]])

        def selection(feature):
            argv = ["test", "--build-dir", str(self.build), "feature", feature]
            with patch.object(sys, "argv", argv), \
                 patch.object(runner, "ROOT", self.build), \
                 patch.object(runner, "registered_suites", return_value=suites), \
                 patch.object(runner.subprocess, "run", side_effect=inventory), \
                 patch.object(runner, "preflight", side_effect=RuntimeError("selected")) as preflight:
                try:
                    runner.main()
                except RuntimeError as error:
                    self.assertEqual(str(error), "selected")
                    return preflight.call_args.args[0]

        selected = selection("first")
        self.assertEqual(invoked, ["map", "matching"])
        self.assertEqual([(case.suite.name, case.selector) for case in selected],
                         [("map-view", "example"), ("matching", "matched"), ("plain", "plain")])

        invoked.clear()
        selected = selection("")
        self.assertEqual(invoked, ["map", "unlabeled"])
        self.assertEqual([(case.suite.name, case.selector) for case in selected],
                         [("unlabeled", "unlabeled")])

        invoked.clear()
        with self.assertRaisesRegex(ValueError, "no tests match 'unknown'"):
            selection("unknown")
        self.assertEqual(invoked, ["map"])

        (sources / "second" / "FeatureTests.cpp").write_text("")
        invoked.clear()
        with self.assertRaisesRegex(ValueError, "GUI ownership differs"):
            selection("first")
        self.assertEqual(invoked, ["map"])


if __name__ == "__main__":
    unittest.main()
