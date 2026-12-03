#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
    printf 'Usage: %s <build-directory> [ctest arguments… | --map-test [QTest arguments…]]\n' "$0" >&2
    exit 2
fi

headless=$(dirname -- "${BASH_SOURCE[0]}")/test-headless.sh
exec dbus-run-session -- bash -s -- "$headless" "$@" <<'AUDIO'
set -euo pipefail

headless=$1
shift
runtime=$(mktemp -d -- "${OSMLIN_RUNTIME_PARENT:-${TMPDIR:-/tmp}}/osmlin-audio.XXXXXX")
export XDG_RUNTIME_DIR="$runtime"
export XDG_STATE_HOME="$runtime/state"
export PIPEWIRE_RUNTIME_DIR="$runtime"
export PULSE_SERVER="unix:$runtime/pulse/native"
unset PIPEWIRE_REMOTE PULSE_SOURCE PULSE_SINK

pipewire > "$runtime/pipewire.log" 2>&1 &
pipewire_pid=$!
pipewire-pulse > "$runtime/pulse.log" 2>&1 &
pulse_pid=$!
wireplumber > "$runtime/wireplumber.log" 2>&1 &
wireplumber_pid=$!
cleanup() {
    local status=$?
    kill "$wireplumber_pid" "$pulse_pid" "$pipewire_pid" 2>/dev/null || true
    wait "$wireplumber_pid" "$pulse_pid" "$pipewire_pid" 2>/dev/null || true
    if [[ $status != 0 ]]; then
        printf 'Private audio logs: %s\n' "$runtime" >&2
    else
        rm -f -- "$runtime/"{pipewire,pulse,wireplumber}.log "$runtime/pulse/pid"
        find "$XDG_STATE_HOME" -depth -delete 2>/dev/null || true
        rmdir -- "$runtime/pulse" 2>/dev/null || true
        rmdir -- "$runtime" 2>/dev/null || true
    fi
}
trap cleanup EXIT

for attempt in {1..50}; do
    [[ -S "$runtime/pulse/native" ]] && pactl info >/dev/null 2>&1 && break
    sleep .1
done
pactl load-module module-null-sink sink_name=osmlin_test >/dev/null
for attempt in {1..50}; do
    pactl list sources short | grep -q 'osmlin_test\.monitor' && break
    sleep .1
done
pactl load-module module-remap-source source_name=osmlin_mic master=osmlin_test.monitor \
    source_properties=device.description=OsmlinTestMicrophone >/dev/null
pactl set-default-source osmlin_mic
for attempt in {1..50}; do
    [[ $(pactl get-default-source) == osmlin_mic ]] && break
    sleep .1
done
[[ $(pactl get-default-source) == osmlin_mic ]]

export OSMLIN_TEST_AUDIO_INPUT=OsmlinTestMicrophone
bash "$headless" "$@"
AUDIO
