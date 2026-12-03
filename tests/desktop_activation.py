#!/usr/bin/env python3
"""Two-process activation regression; run inside scripts/test-headless.sh."""
import os
import pathlib
import subprocess
import sys
import tempfile
import time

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
                     ("--shortcut", "search"), (str(gpx),)]:
            result = launch(*args)
            assert result.returncode == 0, (args, result.stderr.decode(errors="replace"))
            assert owner.poll() is None
        deadline = time.monotonic() + 10
        while not list((root / "data").rglob("*.gpx")) and time.monotonic() < deadline:
            time.sleep(.1)
        assert list((root / "data").rglob("*.gpx")), "GPX was not imported"
        for args in [("geo:999,999",), ("--shortcut", "invalid"),
                     ("https://example.com/a.gpx",), ("file.gpx", "file.osf", "other.osf"),
                     ("--check-due-live-updates",)]:
            result = launch(*args)
            assert result.returncode != 0, args
        print("warm focus request, geo, shortcut, GPX import and malformed/updater rejection passed")
    finally:
        owner.terminate()
        try:
            owner.wait(timeout=10)
        except subprocess.TimeoutExpired:
            owner.kill()
            owner.wait()
        log.close()
