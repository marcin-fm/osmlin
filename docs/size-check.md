# Source size ratchet

Run `python3 scripts/check-size.py --base BASE_COMMIT` from a Git worktree,
after fetching the intended base. Use the actual target branch tip or its
commit hash, rather than assuming every change targets the same branch.
The check snapshots the index plus working-tree edits and non-ignored untracked
files into a temporary index; the real index is unchanged. Renames detected by
Git are compared to their original file. The base must be an available commit.

The check covers `.cpp`, `.h`, `.qml` and `.js` files below `src/`, `qml/`
and `tests/`, as well as the historical `features/` root so comparisons to
older commits recognize moves. It excludes directories named `fixtures`, `data`, `generated`,
`third_party` or `translations`. Only these files count toward the 20 direct
source files per directory limit; assets, generated code, third-party code and
fixture data are not measured. File limits are 1,000 C++ lines, 500 header
lines and 800 QML or JavaScript lines, counting all physical lines including comments and
blank lines. Existing violations are allowed to remain or shrink, but a new
violation or growth above a limit fails. Directory moves are judged by the
count at each path. Heuristic Git rename detection may not recognize heavily
rewritten moves; review those as new files.

If a larger, coherent file or directory is genuinely preferable, add an entry
to `scripts/size-exceptions.json`, for example:

```json
{"kind": "file", "path": "src/example/Example.cpp", "max": 1100,
 "reason": "Keeps the transaction and its rollback together"}
```

`kind` is `file` or `directory`, `path` is an exact repository-relative path,
and `max` is the maximum permitted lines or direct files. Each exception must
explain a concrete reason and is printed when used. Review and remove it when
no longer needed. Every entry is also reported as `RETAINED` when its item is
still oversized and within its cap, `STALE` when the item is absent or no
longer oversized, or `OVER CAP` when the oversized item exceeds its cap.
These reports are advisory: the normal growth ratchet determines failure, so
an unchanged pre-existing violation above its cap does not fail. Do not pack code, delete assertions, or split unrelated
pieces merely to satisfy the limit.

Function and test-example lengths are not reported: a reliable inventory across
C++, QML and JavaScript needs language-aware parsing, and a regex would be
misleading. Review those manually (initial targets: 100 lines per function,
60 per test, preferably under 30). For test refactors, build every registered
QtTest executable before comparing suite, function, and data-row inventories
with `scripts/test list`; discovery fails if any registered executable is
missing and cannot provide a trustworthy partial inventory. Account for every
removed selector and assertion with surviving coverage under equivalent
preconditions, as described in `tests/AGENTS.md`.

The Source size GitHub Actions workflow runs the checker tests and checks each
pull request's merge checkout against the exact base SHA from the event. It
fetches full history so that commit is available, including for pull requests
from forks. A base branch update requires an updated pull request check. The
check does not replace review: exceptions and their reasons must be reviewed,
and making the check required is a repository settings decision.
