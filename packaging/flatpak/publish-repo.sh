#!/usr/bin/env bash
set -euo pipefail

site=${1:?usage: publish-repo.sh SITE INPUT_BUNDLES}
bundles=${2:?usage: publish-repo.sh SITE INPUT_BUNDLES}
: "${FLATPAK_GPG_PRIVATE_KEY:?base64-encoded signing key is required}"
: "${FLATPAK_GPG_FINGERPRINT:?signing key fingerprint is required}"
: "${FLATPAK_SITE_URL:?public Pages URL is required}"

app_id=io.github.marcin_fm.osmlin
branch=development
repo="$site/repo"
gpg_home=$(mktemp -d)
trap 'rm -rf -- "$gpg_home"' EXIT

printf '%s' "$FLATPAK_GPG_PRIVATE_KEY" | base64 --decode |
    gpg --homedir "$gpg_home" --batch --import
unset FLATPAK_GPG_PRIVATE_KEY
public_key=$(gpg --homedir "$gpg_home" --batch --export "$FLATPAK_GPG_FINGERPRINT" | base64 -w0)
test -n "$public_key"

mkdir -p "$repo"
ostree --repo="$repo" init --mode=archive
for arch in aarch64 x86_64; do
    bundle="$bundles/osmlin-$arch.flatpak"
    test -s "$bundle"
    flatpak build-import-bundle --no-update-summary "$repo" "$bundle"
    ostree --repo="$repo" rev-parse "app/$app_id/$arch/$branch" >/dev/null
    flatpak build-sign --arch="$arch" --gpg-homedir="$gpg_home" \
        --gpg-sign="$FLATPAK_GPG_FINGERPRINT" "$repo" "$app_id" "$branch"
done

flatpak build-update-repo --title="osmlin development" \
    --homepage=https://github.com/marcin-fm/osmlin \
    --default-branch="$branch" --gpg-homedir="$gpg_home" \
    --gpg-sign="$FLATPAK_GPG_FINGERPRINT" "$repo"
test -s "$repo/summary.sig"
for arch in aarch64 x86_64; do
    ostree --repo="$repo" cat "appstream2/$arch" appstream.xml |
        grep -F "<id>$app_id</id>" >/dev/null
done

url=${FLATPAK_SITE_URL%/}
cat >"$site/osmlin.flatpakrepo" <<EOF
[Flatpak Repo]
Title=osmlin development
Url=$url/repo/
Homepage=https://github.com/marcin-fm/osmlin
DefaultBranch=$branch
GPGKey=$public_key
EOF
cat >"$site/osmlin.flatpakref" <<EOF
[Flatpak Ref]
Title=osmlin
Name=$app_id
Branch=$branch
Url=$url/repo/
IsRuntime=false
RuntimeRepo=https://dl.flathub.org/repo/flathub.flatpakrepo
GPGKey=$public_key
EOF
touch "$site/.nojekyll"
