#!/usr/bin/env bash
set -euo pipefail

project_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
upstream_root=${2:-"$project_root/.."}
native_root=${1:-"$project_root/build/native"}
mkdir -p -- "$native_root"
native_root=$(cd -- "$native_root" && pwd)
upstream_root=$(cd -- "$upstream_root" && pwd)

prepare() {
    local upstream=$1 revision=$2 name=$3
    shift 3
    if [[ -d "$native_root/$name" ]]; then
        return
    fi

    local staging
    staging=$(mktemp -d "$native_root/.$name.XXXXXX")
    if git -C "$upstream_root/$upstream" archive "$revision" | tar -xf - -C "$staging" &&
        apply_patches "$staging" "$@"; then
        if [[ "$name" == core ]]; then
            cp -- "$patches/skia-cstdint.patch" "$staging/externals/skia/patches/3-cstdint.patch"
            cp -- "$patches/skia-f16c.patch" "$staging/externals/skia/patches/4-f16c.patch"
        fi
        mv -T -- "$staging" "$native_root/$name"
    else
        rm -rf -- "$staging"
        return 1
    fi
}

apply_patches() {
    local staging=$1 patch
    shift
    for patch in "$@"; do
        GIT_CEILING_DIRECTORIES="$native_root" git -C "$staging" apply "$patch" || return 1
    done
}

patches="$project_root/patches/native"
# The Linux patches are written against these native revisions. The sibling
# repositories can move forward independently without changing a clean build.
prepare OsmAnd-build 54356f2a6d1d07fe67510a25ec7912c0c63b277d build
prepare OsmAnd-core-legacy 33179611b2f4e12e57c0f8968605f67c1f68230b core-legacy \
    "$patches/0002-legacy-logging.patch" \
    "$patches/legacy-modern-renderer.patch" \
    "$patches/legacy-size-gpx-lanes.patch" \
    "$patches/legacy-hh-result-lifetime.patch"
prepare OsmAnd-core 8559d61432357d9c303dc7e28313fe5598008748 core \
    "$patches/0001-core-qt6.patch" \
    "$patches/0003-explicit-obf-sources.patch" \
    "$patches/0004-cached-obf-moved-sections.patch" \
    "$patches/0005-desktop-egl-loader.patch" \
    "$patches/0006-raster-program-lifetime.patch" \
    "$patches/0007-vector-core-profile-vao.patch" \
    "$patches/0008-style-attribute-iterator.patch" \
    "$patches/0009-style-optimization-iterator.patch" \
    "$patches/0010-linux-gles-headers.patch" \
    "$patches/0011-gles-qt6-extension-split.patch" \
    "$patches/core-linux-gles.patch" \
    "$patches/core-cmake-qt6.patch" \
    "$patches/core-qt6-symbol-count.patch" \
    "$patches/core-polygon-upload.patch" \
    "$patches/core-marker-upload.patch" \
    "$patches/core-address-street-city.patch" \
    "$patches/core-address-postcodes.patch" \
    "$patches/core-gpx-hidden-group.patch" \
    "$patches/core-gpx-stable-serialization.patch" \
    "$patches/core-gpx-turn-lanes.patch" \
    "$patches/core-gpx-invalid-input.patch" \
    "$patches/core-gpx-namespace.patch" \
    "$patches/core-linux-routing.patch" \
    "$patches/core-geotiff-local-coverage.patch" \
    "$patches/core-online-raster-images.patch" \
    "$patches/core-renderer-release-lock.patch" \
    "$patches/core-route-attribute.patch" \
    "$patches/core-weather-provider-lifetime.patch" \
    "$patches/core-weather-request-flags.patch" \
    "$patches/core-weather-network-optout.patch" \
    "$patches/core-webclient-reply-lifetime.patch"
# Existing native trees predate the marker upload hook. Apply it in place
# without replacing the tree (and its downloaded dependencies).
if ! GIT_CEILING_DIRECTORIES="$native_root" git -C "$native_root/core" apply --reverse --check "$patches/core-marker-upload.patch" 2>/dev/null; then
    if ! GIT_CEILING_DIRECTORIES="$native_root" git -C "$native_root/core" apply "$patches/core-marker-upload.patch"; then
        echo "Cannot apply marker upload patch to $native_root/core. Preserve local changes and resolve the conflict, or configure a fresh build directory." >&2
        exit 1
    fi
fi
prepare OsmAnd-resources 8169ef810ad19580743dd5f614d3f85db61d69ba resources \
    "$patches/resources-cmake.patch" \
    "$patches/resources-depfile.patch"
