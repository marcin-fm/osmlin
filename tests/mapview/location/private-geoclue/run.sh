#!/bin/bash
set -euo pipefail
test "$#" -eq 1
binary="$(realpath "$1")"
dir="$(cd "$(dirname "$0")" && pwd)"
runtime="$(mktemp -d "${TMPDIR:-/tmp}/osmlin-private-geoclue.XXXXXXXX")"
runner=
interrupted=0
interrupt() {
    interrupted=$1
    if [[ -n "$runner" ]]; then
        kill -TERM -- "-$runner" 2>/dev/null || true
    fi
}
cleanup() {
    local status=$?
    trap '' HUP INT TERM
    if [[ -n "$runner" ]]; then
        # Only the process group created for this invocation is ours.
        kill -KILL -- "-$runner" 2>/dev/null || true
        wait -f "$runner" 2>/dev/null || true
    fi
    if (( status != 0 )) && [[ -s "$runtime/mock.log" ]]; then
        cat -- "$runtime/mock.log" >&2 || true
    fi
    rm -rf -- "$runtime"
}
trap cleanup EXIT
trap 'interrupt 129' HUP
trap 'interrupt 130' INT
trap 'interrupt 143' TERM
chmod 700 "$runtime"
mkdir "$runtime/home" "$runtime/data" "$runtime/cache" "$runtime/config" "$runtime/run" "$runtime/tmp"
export HOME="$runtime/home" XDG_DATA_HOME="$runtime/data" XDG_CACHE_HOME="$runtime/cache"
export XDG_CONFIG_HOME="$runtime/config" XDG_RUNTIME_DIR="$runtime/run" TMPDIR="$runtime/tmp"
# Do not activate installed services when the mock releases a bus name.
cat > "$runtime/bus.conf" <<'EOF'
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <policy context="default">
    <allow own="*"/>
    <allow send_destination="*"/>
    <allow receive_sender="*"/>
  </policy>
</busconfig>
EOF
export QT_QPA_PLATFORM=offscreen QT_LOGGING_RULES='qt.positioning.*=false'
unset QT_DEBUG_PLUGINS QT_LOGGING_CONF QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
export OSMLIN_MOCK_TOKEN="$(cat /proc/sys/kernel/random/uuid)"
if (( interrupted )); then exit "$interrupted"; fi
# Give timeout and its private bus, mock and test their own process group.
set -m
timeout --kill-after=3s 75s dbus-run-session --config-file="$runtime/bus.conf" -- bash -c '
    set -euo pipefail
    test -n "${DBUS_SESSION_BUS_ADDRESS:-}"
    export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
    /usr/bin/python3 "$1/mock.py" > "$2/mock.log" 2>&1 &
    mock=$!
    trap '\''kill "$mock" 2>/dev/null || true; wait "$mock" 2>/dev/null || true'\'' EXIT
    for i in {1..100}; do
        if grep -qx mock-ready "$2/mock.log"; then break; fi
        if ! kill -0 "$mock" 2>/dev/null; then
            echo "Mock failed to start"; exit 1
        fi
        sleep 0.05
    done
    grep -qx mock-ready "$2/mock.log" || { echo "Mock startup timed out"; exit 1; }
    "$3"
' _ "$dir" "$runtime" "$binary" &
runner=$!
set +m

status=0
if (( ! interrupted )); then
    wait -f "$runner" || status=$?
fi
if (( interrupted )); then
    trap '' HUP INT TERM
    kill -TERM -- "-$runner" 2>/dev/null || true
    wait -f "$runner" || true
    exit "$interrupted"
fi
exit "$status"
