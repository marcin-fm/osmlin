#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
    printf 'Usage: %s <build-directory> [ctest arguments… | --map-test [QTest arguments…] | --executable <path> [arguments…]]\n' "$0" >&2
    exit 2
fi

build=$1
runtime_parent=${OSMLIN_RUNTIME_PARENT:-${TMPDIR:-/tmp}}
shift
runtime=$(mktemp -d -- "$runtime_parent/osmlin-wayland.XXXXXX")
cleanup() {
    if [[ -n ${weston_pid:-} ]]; then
        kill "$weston_pid" 2>/dev/null || true
        wait "$weston_pid" 2>/dev/null || true
    fi
    rm -f -- "$runtime/weston.log"
    rmdir -- "$runtime" 2>/dev/null || true
}
trap cleanup EXIT

export XDG_RUNTIME_DIR="$runtime"
export WAYLAND_DISPLAY=osmlin-headless
export QT_QPA_PLATFORM=wayland
unset DISPLAY WAYLAND_SOCKET

weston --backend=headless --renderer=gl --fake-seat --socket="$WAYLAND_DISPLAY" \
    --width=1280 --height=960 --idle-time=0 --no-config --log="$runtime/weston.log" &
weston_pid=$!
for attempt in {1..50}; do
    [[ -S "$runtime/$WAYLAND_DISPLAY" ]] && break
    kill -0 "$weston_pid" 2>/dev/null || break
    sleep .1
done

if [[ ! -S "$runtime/$WAYLAND_DISPLAY" ]]; then
    cat "$runtime/weston.log" >&2
    exit 1
fi

case ${1:-} in
    --map-test)
        shift
        "$build/osmlin-map-test" "$@"
        ;;
    --executable)
        shift
        "$@"
        ;;
    *)
        ctest --test-dir "$build" --output-on-failure "$@"
        ;;
esac
