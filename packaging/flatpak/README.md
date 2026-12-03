# osmlin development Flatpak

Phase 2.5 produces installable `aarch64` (ARM64) and `x86_64` (AMD64) bundles on native GitHub Actions runners. This first workflow exports a temporary Flatpak repository per runner, installs from that repository for a smoke test, and uploads a `.flatpak` bundle for each architecture. A signed, hosted update repository is a separate release step.

## Install a CI bundle

Download and unzip the matching `osmlin-flatpak-aarch64` or `osmlin-flatpak-x86_64` artifact from the [Flatpak workflow](../../.github/workflows/flatpak.yml). Install it as your normal user. On Phosh, open osmlin from the app grid for tests that require access to the local seat.

```sh
flatpak remote-add --user --if-not-exists flathub \
    https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user --bundle "./osmlin-$(flatpak --default-arch).flatpak"
flatpak run io.github.marcin_fm.osmlin//development
```

The ARM64 build uses OpenGL ES 3 for the phone; AMD64 uses desktop OpenGL. The bundle includes the native OsmAnd libraries and matching PROJ database. KDE Frameworks, Kirigami, and Qt come from the KDE 6.11 runtime.

## Build locally

From the repository root, add Flathub as above, then run `flatpak-builder` on the target architecture. Run this from a clean checkout: the manifest reads the current source tree. The top-level OsmAnd revisions match `scripts/prepare-native.sh`; the existing upstream build scripts still download their native dependencies during the build.

```sh
work=$(mktemp -d)
app=io.github.marcin_fm.osmlin
flatpak-builder --user --install-deps-from=flathub --default-branch=development \
    --state-dir="$work/state" --repo="$work/repo" "$work/build" \
    "packaging/flatpak/$app.json"
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$work/repo" "osmlin-$(flatpak --default-arch).flatpak" "$app" development
```

CI checks the installed architecture, application startup through `--version`, and the staged native libraries, PROJ database, desktop entry, and icon. Use the actual phone to verify map rendering, touch, GPS, and compass; successful access to a sensor from the host does not verify access from the Flatpak.
