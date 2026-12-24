# Code organization and refactoring

Make a change easy to locate, understand, and verify. Organize by feature and
workflow, keep decisions with the state they govern, and preserve observable
behavior unless a behavior change is the explicit purpose of the patch.

## Find the feature

Use the existing feature vocabulary across `src/`, `qml/`, and `tests/`.
Implementation and header files usually belong together; feature UI belongs
under its QML directory, and tests belong under the matching feature directory.
Map-view integration tests live under `tests/mapview/<feature>/`.

For example, Help spans `src/help/HelpContent.cpp`,
`qml/help/HelpPage.qml` and `qml/help/HelpCatalog.js`, with non-GUI tests in
`tests/help/` and its window integration test in
`tests/mapview/help/HelpTests.cpp`. Routing behavior is in `src/routing/`;
tracks are in `src/tracks/` and `qml/tracks/`. These are examples of the
current layout, not a requirement to move code that already has a clear owner.

Keep the application entry points recognizable: `src/main.cpp` assembles
startup and services, while `qml/Main.qml` composes the window and connects
workflows. Feature behavior belongs with the feature owner. A helper is useful
when it owns a cohesive responsibility; a class that only forwards calls or
needs broad access to sibling state is not a useful boundary.

## Make boundaries explicit

- Extract UI with explicit inputs and signals for actions owned by its caller.
  Keep temporary presentation state local; keep persistent settings and
  workflow rules with their existing owner. Avoid reaching into `root` or
  sibling component IDs.
- Keep orchestration visible at the call site and pass only the dependencies
  the component needs. Keep state transitions, cancellation, and cleanup
  together when they form one lifecycle.
- Treat shared entry points and build/resource definitions as cross-feature
  surfaces. Check their callers and registrations before changing them.
- Prefer readable control flow and cohesive ownership over line-count
  reduction. Do not split unrelated code or add forwarding layers just to make
  files smaller.

## Preserve Qt and resource identities

QML files, relative JavaScript imports, resource aliases, and module paths form
part of how the app loads its UI. When moving a component, inspect the existing
`qt_add_qml_module(osmlin ...)` and test resource setup in `CMakeLists.txt`.
Update resource aliases and direct source-path references where needed; keep
the `Osmlin` module and existing target structure. Preserve settings keys,
on-disk formats, test selectors, and native/render-thread ownership.

The Help UI is a useful example: `qml/help/HelpPage.qml` imports
`HelpCatalog.js` relatively, and `HelpTest::browsesHelpWithTouch()` in
`tests/mapview/help/HelpTests.cpp` exercises the packaged page in the window.
When changing UI packaging or resource paths, check app startup as well as an
appropriate test that loads the window; a test bundle alone does not establish
that the app loads its resources.

## Keep tests discoverable

Place app-less rules in the relevant `tests/<feature>/` directory. Put GUI
journeys under `tests/mapview/<feature>/`. Name cases for observable behavior,
show condition, action, and expected result, and keep independent expectations
literal. Use the lightest valid environment; use the real window and fixtures
when rendering, touch, or navigation is part of the behavior.

For a map-view case, keep its declaration in `tests/MapViewTest.h` and
implementation in the relevant `tests/mapview/` source. The existing
`osmlin-map-test` target and CMake registration are in `CMakeLists.txt`.
Feature-owned GUI suites have their own registrations; follow the existing
pattern for the feature rather than adding a parallel runner.

Before reorganizing tests, build all registered QtTest executables, then
compare discovery output from both trees:

```sh
cmake --build build
scripts/test list
```

Account for every removed selector and assertion with surviving coverage under
equivalent preconditions. For focused verification, first build the relevant
target if needed, then select a case, suite, or feature with `scripts/test`;
for example:

```sh
scripts/test feature help
scripts/test suite help-gui
```

These are focused checks, not the full gate. See the [test and verification
guide](guide.md#tests) for launcher behavior, fixtures, and gate requirements.

## Review a move or extraction

1. State the behavior and responsibility being moved, its current owner, and
   the intended owner.
2. Keep mechanical moves separate from behavior changes so each can be
   reviewed independently.
3. Trace the UI entry point through state changes and persistence, then back to
   the visible result. Check callers, resource paths, settings, and test
   registration affected by the move.
4. Run the narrowest relevant checks and inspect their results. For a test
   reorganization, also compare before/after discovery and assertion coverage.
   Report only checks actually run; a focused pass is not a full-gate result.

For size-ratchet scope and exceptions, see [Source size ratchet](size-check.md).
