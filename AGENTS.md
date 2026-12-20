# Repository guidance

- In an isolated or otherwise external worktree, inspect and read every applicable `AGENTS.md` from that worktree's root through the target directory before editing; the primary checkout's nested instructions do not carry over.
- Prioritize OsmAnd behavior parity, then interface parity, task completion, and maintainability. When behavior is uncertain, compare the equivalent OsmAnd Android flow. Record remaining behavior gaps in `MISSING_FUNCTIONALITY.md`; a structural refactor alone does not complete one.
- Follow the existing ownership boundaries and keep related implementation, headers, and tests together where the build layout permits. Preserve `Osmlin`, resource URLs/aliases and relative imports, settings keys, file formats, test selectors, and native/render-thread lifetimes. Keep mechanical moves separate from behavior changes; after a QML/resource move, verify app startup as well as a test that loads the UI.
- Prefer readable code and visible control flow over line-count targets or forwarding layers. Extend existing build and test definitions rather than creating parallel targets or selectors.
- For source/UI ownership boundaries, use `src/map/gestures/TwoFingerGesturePolicy.h` with `tests/map/TwoFingerGesturePolicyTest.cpp` as an app-less policy boundary, and `tests/mapview/help/HelpTests.cpp` as an example of testing rendered QML and delivered input through the real window.
- For file, directory, function, or test-size decisions, read `docs/size-check.md`; compare the before/after inventories (build every registered QtTest executable first) and account for removed assertions under equivalent preconditions.
- For build and test commands, see `docs/guide.md`. Choose the narrowest check that proves the change; a focused check is not the full gate.
- When writing tests, including feature-local tests, follow `tests/AGENTS.md`.
