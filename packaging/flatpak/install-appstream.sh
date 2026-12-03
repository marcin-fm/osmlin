#!/usr/bin/env bash
set -euo pipefail

app_id=io.github.marcin_fm.osmlin
prefix=${1:-/app}
share="$prefix/share"

mv "$share/applications/osmlin.desktop" "$share/applications/$app_id.desktop"
desktop-file-edit --set-icon="$app_id" "$share/applications/$app_id.desktop"
mv "$share/icons/hicolor/scalable/apps/osmlin.svg" \
    "$share/icons/hicolor/scalable/apps/$app_id.svg"
mv "$share/mime/packages/osmlin-mime.xml" "$share/mime/packages/$app_id.xml"
install -Dm644 "packaging/flatpak/$app_id.metainfo.xml" "$share/metainfo/$app_id.metainfo.xml"

# Compose with the KDE SDK's AppStream tools on both architectures.
appstreamcli compose --no-net --prefix=/ --origin="$app_id" \
    --result-root="$prefix" --data-dir="$share/app-info/xmls" \
    --icons-dir="$share/app-info/icons/flatpak" --components="$app_id" "$prefix"
test -s "$share/app-info/xmls/$app_id.xml.gz"
