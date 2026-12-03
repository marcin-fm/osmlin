#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 || $1 != /* || $2 != /* ]]; then
    echo "Usage: $0 /absolute/build /absolute/empty-test-directory" >&2
    exit 2
fi
build=$1
testroot=$2
if [[ ! -d $testroot || -n $(find "$testroot" -mindepth 1 -maxdepth 1 -print -quit) ]]; then
    echo "Test directory must already exist and be empty" >&2
    exit 2
fi
export HOME="$testroot/home"
export XDG_CONFIG_HOME="$HOME/config"
export XDG_DATA_HOME="$HOME/data"
export XDG_CACHE_HOME="$HOME/cache"
export XDG_RUNTIME_DIR="$testroot/runtime"
mkdir -p "$XDG_CONFIG_HOME/osmlin" "$XDG_DATA_HOME/osmlin/osmlin" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
printf 'config sentinel\n' > "$XDG_CONFIG_HOME/osmlin/sentinel"
printf 'data sentinel\n' > "$XDG_DATA_HOME/osmlin/osmlin/sentinel"
prefix="$testroot/prefix"
cmake --install "$build" --prefix "$prefix" --component Runtime
desktop-file-validate "$prefix/share/applications/osmlin.desktop"
test -f "$prefix/share/icons/hicolor/scalable/apps/osmlin.svg"
test -f "$prefix/bin/core/libOsmAndCore_shared.so"
test -f "$prefix/bin/resources/libOsmAndCore_ResourcesBundle_shared.so"
test -s "$prefix/bin/resources/proj/proj.db"
mkdir -p "$testroot/mime/packages"
cp "$prefix/share/mime/packages/osmlin-mime.xml" "$testroot/mime/packages/"
update-mime-database "$testroot/mime"
grep -q 'application/x-osmand-obf' "$testroot/mime/globs2"
grep -q 'application/x-osmand-travel-obf' "$testroot/mime/globs2"
grep -q 'application/x-osmand-backup' "$testroot/mime/globs2"
QT_QPA_PLATFORM=offscreen "$prefix/bin/osmlin" --version
cmake --install "$build" --prefix "$prefix" --component Runtime
test "$(cat "$XDG_CONFIG_HOME/osmlin/sentinel")" = 'config sentinel'
test "$(cat "$XDG_DATA_HOME/osmlin/osmlin/sentinel")" = 'data sentinel'
echo "Staged install and reinstall checks passed"
