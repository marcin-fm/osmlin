# Contributing

Start by locating the workflow and its current owner in
[Code organization and refactoring](code-organization.md). Preserve existing
behavior unless the change explicitly intends otherwise, and keep the patch
focused enough to review.

## Choose the right owner

Keep presentation and temporary interaction state in the QML component that
presents it. Keep domain rules, persistence, asynchronous operations, and
their error handling with the existing feature owner, whether that owner is
C++ or a UI component. `qml/Main.qml` composes the window and connects
workflows; it is not the default home for feature-specific behavior. Pass
explicit inputs and signals across component boundaries.

## Verify the change

Use the feature's existing test pattern. The
[test guidance](../tests/AGENTS.md) covers placement and discovery; the
[developer guide](guide.md) explains build and verification commands. Run a
focused check for the changed behavior, and do not describe it as the full
gate.

For code layout, Qt resources, and move/extraction checks, see
[Code organization and refactoring](code-organization.md). For source-size
limits and exceptions, see the [source size ratchet](size-check.md).
