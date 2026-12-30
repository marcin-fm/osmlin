#!/usr/bin/env python3
"""Enforce first-party source file and directory size limits."""

import argparse
import collections
import os
from pathlib import PurePosixPath
import shutil
import subprocess
import sys
import tempfile


# Keep the historical root so rename comparisons work against older commits.
ROOTS = ("src", "qml", "tests", "features")
LIMITS = {".cpp": 1000, ".h": 500, ".qml": 800, ".js": 800}
EXCLUDED = {"fixtures", "data", "generated", "third_party", "translations"}


def git(*args, env=None):
    return subprocess.check_output(["git", *args], env=env)


def included(path):
    parts = PurePosixPath(path).parts
    return (len(parts) > 1 and parts[0] in ROOTS
            and not EXCLUDED.intersection(parts[1:-1])
            and PurePosixPath(path).suffix in LIMITS)


def lines(content):
    return content.count(b"\n") + bool(content and not content.endswith(b"\n"))


def inventory(revision, env):
    entries = git("ls-tree", "-r", "-z", "--full-tree", revision, env=env)
    result = {}
    for entry in entries.split(b"\0"):
        if not entry:
            continue
        metadata, raw_path = entry.split(b"\t", 1)
        mode, kind, object_id = metadata.split()
        path = os.fsdecode(raw_path)
        if kind == b"blob" and mode != b"120000" and included(path):
            result[path] = object_id
    return result


def blob_lines(object_ids, env):
    ids = sorted(set(object_ids))
    if not ids:
        return {}
    data = subprocess.run(
        ["git", "cat-file", "--batch"], input=b"".join(oid + b"\n" for oid in ids),
        stdout=subprocess.PIPE, check=True, env=env).stdout
    result = {}
    offset = 0
    for oid in ids:
        end = data.index(b"\n", offset)
        header = data[offset:end].split()
        if len(header) != 3 or header[0] != oid or header[1] != b"blob":
            raise ValueError(f"unexpected cat-file response for {oid!r}")
        size = int(header[2])
        start = end + 1
        content = data[start:start + size]
        if len(content) != size or data[start + size:start + size + 1] != b"\n":
            raise ValueError(f"truncated cat-file response for {oid!r}")
        result[oid] = lines(content)
        offset = start + size + 1
    return result


def directory_counts(paths):
    return collections.Counter(str(PurePosixPath(path).parent) for path in paths)


def check(base):
    base = git("rev-parse", "--verify", "--end-of-options", base + "^{commit}").decode().strip()
    existing_index = os.fsdecode(git("rev-parse", "--git-path", "index").strip())
    with tempfile.TemporaryDirectory(prefix="osmlin-size-") as directory:
        env = os.environ.copy()
        env["GIT_INDEX_FILE"] = os.path.join(directory, "index")
        if os.path.exists(existing_index):
            shutil.copyfile(existing_index, env["GIT_INDEX_FILE"])
        else:
            git("read-tree", "HEAD", env=env)
        # A private index snapshots staged, unstaged and non-ignored untracked
        # files together without modifying the developer's index.
        tracked = git("ls-files", "-z", "--", *ROOTS, env=env).split(b"\0")
        roots = [root for root in ROOTS if os.path.lexists(root)
                 or any(p.startswith(os.fsencode(root) + b"/") for p in tracked)]
        if roots:
            git("add", "-A", "--", *roots, env=env)
        current = git("write-tree", env=env).decode().strip()
        before = inventory(base, env)
        after = inventory(current, env)
        old_paths = set(before)
        new_paths = set(after)
        sizes = blob_lines(list(before.values()) + list(after.values()), env)
        changes = git("diff-tree", "-r", "-z", "--name-status", "-M", base, current, env=env).split(b"\0")
        renames = {}
        it = iter(changes)
        for status in it:
            if not status:
                break
            old = os.fsdecode(next(it))
            if status.startswith((b"R", b"C")):
                new = os.fsdecode(next(it))
                if status.startswith(b"R"):
                    renames[new] = old
        failures = []

        def violation(kind, path, old, new, limit):
            if new > limit:
                failures.append(f"{kind} {path}: {old} -> {new} (limit {limit})")

        for path in sorted(new_paths):
            old_path = renames.get(path, path)
            old = sizes[before[old_path]] if old_path in old_paths else 0
            new = sizes[after[path]]
            violation("file", path, old, new, LIMITS[PurePosixPath(path).suffix])

        old_dirs = directory_counts(before)
        new_dirs = directory_counts(after)
        for path, count in sorted(new_dirs.items()):
            violation("directory", path, old_dirs[path], count, 20)
        print(f"Compared {len(new_paths)} source files with {base}.")
        for failure in failures:
            print(f"FAIL {failure}")
        return bool(failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", required=True, help="explicit Git commit to compare against")
    args = parser.parse_args()
    try:
        os.chdir(os.fsdecode(git("rev-parse", "--show-toplevel").strip()))
        return check(args.base)
    except (subprocess.CalledProcessError, OSError, ValueError) as error:
        print(f"size check: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
