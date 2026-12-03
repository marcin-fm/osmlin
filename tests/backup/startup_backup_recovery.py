#!/usr/bin/env python3
"""Exercise the actual executable's startup resource recovery in isolated XDG homes."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def run(executable, case):
    with tempfile.TemporaryDirectory(prefix="osmlin-recovery-", dir=os.environ.get("OSMLIN_FIXTURE_TMP")) as tmp:
        root = Path(tmp)
        env = os.environ.copy()
        env.update(HOME=str(root), XDG_CONFIG_HOME=str(root / "config"),
                   XDG_DATA_HOME=str(root / "data"), XDG_CACHE_HOME=str(root / "cache"),
                   QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
        data = root / "data" / "osmlin" / "osmlin"
        maps, styles = data / "maps", data / "rendering"
        maps.mkdir(parents=True)
        styles.mkdir()
        original = b"interrupted map"
        target = maps / "pending.obf"
        target.write_bytes(b"user changed map" if case == "refusal" else original)
        sentinel = styles / "existing.render.xml"
        sentinel.write_bytes(b"existing style")
        journal = data / "backup-metadata.json.restore"
        journal_data = json.dumps({"version": 1, "resources": [
            {"kind": "map", "name": target.name, "sha256": hashlib.sha256(original).hexdigest()},
            {"kind": "style", "name": "not-installed.render.xml",
             "sha256": hashlib.sha256(b"pending").hexdigest()}]})
        linked = root / "external-journal"
        if case == "symlink":
            linked.write_text(journal_data)
            journal.symlink_to(linked)
        else:
            journal.write_text(journal_data)
        process = subprocess.Popen([executable], env=env, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT)
        try:
            if case == "rollback":
                deadline = time.monotonic() + 45
                while journal.exists() and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(.1)
                assert not journal.exists(), "startup did not complete rollback"
                assert not target.exists(), "installed interrupted file was not removed"
                assert sentinel.read_bytes() == b"existing style", "unrelated style changed"
                assert process.poll() is None, "app exited unexpectedly after recovery"
            else:
                process.wait(timeout=45)
                assert process.returncode != 0, "startup did not refuse modified file"
                expected = b"user changed map" if case == "refusal" else original
                assert target.read_bytes() == expected, "map was lost"
                assert journal.exists(), "journal was lost on refusal"
                assert sentinel.read_bytes() == b"existing style", "unrelated style changed"
                if case == "symlink":
                    assert journal.is_symlink() and linked.read_text() == journal_data, "journal link was followed"
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                output = process.communicate(timeout=10)[0]
            except subprocess.TimeoutExpired:
                process.kill()
                output = process.communicate()[0]
            print(f"{case}: exit={process.returncode}")
            print(output.decode(errors="replace"))
        if case == "refusal":
            # Repair the conflict without discarding the journal, then restart.
            target.write_bytes(original)
            retry = subprocess.Popen([executable], env=env, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 45
                while journal.exists() and retry.poll() is None and time.monotonic() < deadline:
                    time.sleep(.1)
                assert not journal.exists() and not target.exists(), "retry did not roll back"
                assert sentinel.read_bytes() == b"existing style", "retry changed unrelated style"
                assert retry.poll() is None, "retry exited unexpectedly"
            finally:
                if retry.poll() is None:
                    retry.terminate()
                try:
                    retry_output = retry.communicate(timeout=10)[0]
                except subprocess.TimeoutExpired:
                    retry.kill()
                    retry_output = retry.communicate()[0]
                print(f"retry: exit={retry.returncode}")
                print(retry_output.decode(errors="replace"))
            print("retry: PASS")
        print(f"{case}: PASS")


if __name__ == "__main__":
    for name in ("rollback", "refusal", "symlink"):
        run(os.path.abspath(sys.argv[1]), name)
