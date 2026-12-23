#!/usr/bin/env python3
"""Two-process activation regression; run inside scripts/test-headless.sh."""
import os
import pathlib
import signal
import subprocess
import sys
import tempfile
import time
import zipfile

app = os.path.abspath(sys.argv[1])
with tempfile.TemporaryDirectory(prefix="activation-", dir=os.environ.get("OSMLIN_RUNTIME_PARENT")) as root:
    root = pathlib.Path(root)
    env = os.environ.copy()
    env.update(HOME=str(root), XDG_CONFIG_HOME=str(root / "config"),
               XDG_DATA_HOME=str(root / "data"), XDG_CACHE_HOME=str(root / "cache"))
    gpx = root / "incoming.gpx"
    gpx.write_text('<?xml version="1.0"?><gpx version="1.1" creator="test" '
                   'xmlns="http://www.topografix.com/GPX/1/1"><trk><name>Activation</name>'
                   '<trkseg><trkpt lat="48" lon="11"/></trkseg></trk></gpx>')
    relative = root / "relative.gpx"
    relative.write_text(gpx.read_text())
    kml_text = ('<kml xmlns="http://www.opengis.net/kml/2.2"><Placemark><name>Cabin</name>'
                '<Point><coordinates>11,48</coordinates></Point></Placemark></kml>')
    kml = root / "incoming-kml.kml"
    kml.write_text(kml_text)
    kmz = root / "incoming-kmz.kmz"
    with zipfile.ZipFile(kmz, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("doc.kml", kml_text)
    log = (root / "app.log").open("w")
    owner = subprocess.Popen([app], env=env, stdout=log, stderr=log)
    try:
        deadline = time.monotonic() + 40
        while not list((root / "config").rglob("storage.lock")) and owner.poll() is None and time.monotonic() < deadline:
            time.sleep(.1)
        log.flush()
        assert list((root / "config").rglob("storage.lock")), "GUI did not acquire storage lock: " + (root / "app.log").read_text()
        # A queued local connection may arrive before the first window is ready.
        def launch(*args):
            return subprocess.run([app, *args], env=env, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, timeout=40)

        for args in [(), ("geo:48.1,11.5",),
                     ("https://osmand.net/map/navigate?end=48.1,11.5",),
                      ("--shortcut", "search"), (str(gpx), kml.as_uri(), kmz.as_uri())]:
            result = launch(*args)
            assert result.returncode == 0, (args, result.stderr.decode(errors="replace"))
            assert owner.poll() is None
        result = subprocess.run([app, relative.name], cwd=root, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, timeout=40)
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        deadline = time.monotonic() + 10
        expected = {"incoming.gpx", "incoming-kml.gpx", "incoming-kmz.gpx", "relative.gpx"}

        def imported_names():
            return {file.name for file in (root / "data").rglob("*.gpx")}

        while not expected.issubset(imported_names()) and time.monotonic() < deadline:
            time.sleep(.1)
        assert expected.issubset(imported_names()), f"Tracks not imported: {expected - imported_names()}"
        for args in [("geo:999,999",), ("--shortcut", "invalid"),
                     ("https://example.com/a.gpx",), ("file.gpx", "file.osf", "other.osf"),
                     ("--check-due-live-updates",)]:
            result = launch(*args)
            assert result.returncode != 0, args
        # A lock owner which cannot service IPC must not cause another writer.
        os.kill(owner.pid, signal.SIGSTOP)
        pending = subprocess.Popen([app, "--shortcut", "my_places"], env=env,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        time.sleep(1)
        assert pending.poll() is None, "launcher unexpectedly escaped the held lock"
        owner.kill()
        owner.wait(timeout=10)
        assert pending.wait(timeout=10) != 0, "disconnected owner was reported as success"
        # Stale lock and socket recovery must allow a new GUI owner.
        owner = subprocess.Popen([app], env=env, stdout=log, stderr=log)
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline:
            locks = list((root / "config").rglob("storage.lock"))
            if locks and locks[0].read_text().splitlines()[0] == str(owner.pid):
                break
            assert owner.poll() is None, "restarted owner exited"
            time.sleep(.1)
        else:
            raise AssertionError("restarted owner did not acquire the lock")
        result = launch("--shortcut", "my_places")
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        assert owner.poll() is None
        print("warm focus request, geo, navigation, shortcut, GPX/KML/KMZ import, malformed/updater rejection, IPC disconnect and restart passed")
    finally:
        owner.terminate()
        try:
            owner.wait(timeout=10)
        except subprocess.TimeoutExpired:
            owner.kill()
            owner.wait()
        log.close()
