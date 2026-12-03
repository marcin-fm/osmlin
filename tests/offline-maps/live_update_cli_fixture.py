#!/usr/bin/env python3
"""Exercise the actual one-shot executable against loopback only."""
import gzip
import http.server
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading


def varint(value):
    out = bytearray()
    while value >= 128:
        out.append((value & 127) | 128)
        value >>= 7
    return bytes(out + bytes([value]))


base_time = 1704067200000
patch_time = base_time + 86400000
section = b"Monaco_europe_24_01_02"
base = bytes.fromhex("08029001") + varint(base_time) + bytes.fromhex("800202")
patch = (bytes.fromhex("08029001") + varint(patch_time) + bytes.fromhex("36000000")
         + bytes([len(section) + 2, 0x12, len(section)]) + section + bytes.fromhex("800202"))
compressed = gzip.compress(patch)
feed = (f'<updates><update name="Monaco_europe_24_01_02.obf.gz" updateDate="24_01_02" '
        f'containerSize="{len(compressed)}" contentSize="{len(patch)}" timestamp="{patch_time}"/>'
        '</updates>').encode()


class Fixture(http.server.BaseHTTPRequestHandler):
    fail = True
    requests = []

    def do_GET(self):
        self.requests.append(self.path)
        if self.path.startswith("/check_live"):
            data = feed
        elif self.path.startswith("/download") and not self.fail:
            data = compressed
        else:
            self.send_error(503)
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *_):
        pass


with tempfile.TemporaryDirectory(prefix="live-cli-", dir=os.environ.get("OSMLIN_FIXTURE_TMP")) as temp:
    root = Path(temp)
    env = os.environ.copy()
    for kind in ("CONFIG", "DATA", "CACHE", "RUNTIME"):
        path = root / kind.lower()
        path.mkdir(mode=0o700)
        env["XDG_" + kind + "_HOME" if kind != "RUNTIME" else "XDG_RUNTIME_DIR"] = str(path)
    maps = root / "data/osmlin/osmlin/maps"
    maps.mkdir(parents=True)
    (maps / "Monaco_europe.obf").write_bytes(base)
    config = root / "config/osmlin/osmlin.conf"
    config.parent.mkdir(parents=True)
    config.write_text("[liveUpdates]\nmonaco_europe\\frequency=2\nmonaco_europe\\wifiOnly=true\n")
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Fixture)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    command = [sys.argv[1], "--check-due-live-updates",
               "--live-update-local-fixture", f"http://127.0.0.1:{server.server_port}"]

    def run(expected=0):
        result = subprocess.run(command, env=env, timeout=30)
        assert result.returncode == expected, (result.returncode, expected)

    try:
        # Loopback fixture mode supplies a deterministic non-Wi-Fi connection.
        run()
        assert not Fixture.requests, Fixture.requests
        assert "monaco_europe\\retries=1" in config.read_text()
        # Opt out of Wi-Fi-only and make a fresh regular check due.
        config.write_text("[liveUpdates]\nmonaco_europe\\frequency=2\nmonaco_europe\\wifiOnly=false\n")
        run(expected=1)
        assert len(Fixture.requests) == 2, Fixture.requests
        assert "monaco_europe\\retries=1" in config.read_text()
        assert not (maps / "live/Monaco_europe_24_01_02.live.obf").exists()
        # A restarted process must respect the persisted future retry.
        run()
        assert len(Fixture.requests) == 2, Fixture.requests
        # Make the saved retry due without changing its retry budget.
        text = config.read_text()
        text = "\n".join(line for line in text.splitlines()
                         if not line.startswith("monaco_europe\\retry=")) + "\n"
        # Invalid retry and future regular alarm would not be due; clear regular alarm too.
        text = "\n".join(line for line in text.splitlines()
                         if not line.startswith("monaco_europe\\next=")) + "\n"
        config.write_text(text)
        Fixture.fail = False
        run()
        assert len(Fixture.requests) == 4, Fixture.requests
        assert (maps / "live/Monaco_europe_24_01_02.live.obf").read_bytes() == patch
        assert (maps / "Monaco_europe.obf").read_bytes() == base
        assert "monaco_europe\\retries=0" in config.read_text()
        print("PASS: Wi-Fi policy, failed transfer, persisted retry, restart and successful local download")
    finally:
        server.shutdown()
        thread.join()
