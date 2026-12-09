# Opt-in private GeoClue regression

This standalone test sends fictional positions through Qt's real `geoclue2`
plugin to `MapLocation`. It creates a new private D-Bus session, points Qt's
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

The runner leaves its private temporary directory for inspection; use a
task-owned `TMPDIR` if its location matters. This is not part of the ordinary
test gate. It establishes plugin-to-application behavior, not real provider,
permission, physical device, accuracy or cache provenance.
