#!/bin/bash
set -euo pipefail
test "$#" -eq 1
binary="$(realpath "$1")"
dir="$(cd "$(dirname "$0")" && pwd)"
runtime="$(mktemp -d "${TMPDIR:-/tmp}/osmlin-private-geoclue.XXXXXXXX")"
chmod 700 "$runtime"
mkdir "$runtime/home" "$runtime/data" "$runtime/cache" "$runtime/config" "$runtime/run" "$runtime/tmp"
export HOME="$runtime/home" XDG_DATA_HOME="$runtime/data" XDG_CACHE_HOME="$runtime/cache"
export XDG_CONFIG_HOME="$runtime/config" XDG_RUNTIME_DIR="$runtime/run" TMPDIR="$runtime/tmp"
export QT_QPA_PLATFORM=offscreen QT_LOGGING_RULES='qt.positioning.*=false'
unset QT_DEBUG_PLUGINS QT_LOGGING_CONF QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
export OSMLIN_MOCK_TOKEN="$(cat /proc/sys/kernel/random/uuid)"
exec timeout 75s dbus-run-session -- bash -c '
    set -euo pipefail
    test -n "${DBUS_SESSION_BUS_ADDRESS:-}"
    export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
    /usr/bin/python3 "$1/mock.py" > "$2/mock.log" 2>&1 &
    mock=$!
    for i in {1..100}; do
        if grep -qx mock-ready "$2/mock.log"; then break; fi
        if ! kill -0 "$mock" 2>/dev/null; then
            echo "Mock failed to start"; cat "$2/mock.log"; exit 1
        fi
        sleep 0.05
    done
    grep -qx mock-ready "$2/mock.log" || { echo "Mock startup timed out"; exit 1; }
    "$3"
' _ "$dir" "$runtime" "$binary"
