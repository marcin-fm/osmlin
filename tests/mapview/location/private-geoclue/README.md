# Opt-in private GeoClue regression

This standalone test sends fictional positions through the native and portal
`LinuxPositionSource` sessions and Qt's stock `geoclue2` plugin to `MapLocation`.
It creates a new private D-Bus session, points Qt's
system bus at that session, and verifies matching bus IDs and a fresh token
from the mock before creating the source. It never uses the host GeoClue
service. It uses a fresh private HOME, XDG data/cache/runtime and temporary
directory, and disables Qt positioning logging. No device is required.

Dependencies: CMake, Ninja, Qt 6 Core/Gui/DBus/Positioning/Qml/Test development
files and GeoClue2 position plugin, `dbus-run-session`, and `/usr/bin/python3`
with `dbus` and `gi`/GLib. Missing dependencies are failures, not skips.

From the repository root, choose a task-owned build directory:

```
cmake -S tests/mapview/location/private-geoclue -B /path/to/private-build -G Ninja
cmake --build /path/to/private-build
ctest --test-dir /path/to/private-build --output-on-failure
```

The runner removes its private temporary directory and prints the mock log
on failure. This is separate from the ordinary test gate. It covers denial and
retry, permission revocation, cancellation, early portal updates, session
filtering, timestamps, motion metadata and varying uncertainty. The private
bus has no activatable services. The tests release and reclaim the portal
name, close a session, and advance a synthetic suspend counter while a
request is pending and while a fix is queued. They verify cancellation,
replacement and rejection of late responses, fixes and closure signals.
This cannot
verify device hardware, real permission prompts or cache provenance.
