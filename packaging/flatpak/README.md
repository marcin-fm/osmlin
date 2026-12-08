# osmlin development Flatpak

Phase 2.5 produces `aarch64` (ARM64) and `x86_64` (AMD64) Flatpaks on native GitHub Actions runners. The publishing job imports both verified builds into one signed repository and deploys it to GitHub Pages.

## Install with updates

After the first successful Pages deployment, download and open
[osmlin.flatpakref](https://marcin-fm.github.io/osmlin/osmlin.flatpakref) in
GNOME Software. It selects the architecture automatically and installs from the
`development` branch. Future builds then appear as updates through the same
remote, subject to GNOME Software's update and notification settings.

The equivalent terminal setup uses the same signed remote:

```sh
flatpak remote-add --user --if-not-exists flathub \
    https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak remote-add --user --if-not-exists osmlin \
    https://marcin-fm.github.io/osmlin/osmlin.flatpakrepo
flatpak install --user osmlin io.github.marcin_fm.osmlin//development
```

If you already installed a standalone CI bundle, use
`flatpak install --user --reinstall osmlin io.github.marcin_fm.osmlin//development`
to switch its update source without deleting its data.

## Enable publishing

In the GitHub repository, select **GitHub Actions** as the Pages source.
In the `github-pages` deployment environment, set `FLATPAK_GPG_PRIVATE_KEY`
as a secret containing a base64-encoded export of a dedicated, noninteractive
Flatpak signing key, and set `FLATPAK_GPG_FINGERPRINT` as a variable containing
its full fingerprint. In **Secrets and variables → Actions**, set the
repository variable `FLATPAK_PUBLISH` to `true`. Keep the same signing key
across releases so existing installations continue to trust updates. If the
environment restricts deployment branches, allow `master`.

Pushes and pull requests do not start Flatpak builds. To publish an update,
complete the applicable non-ARM64 verification and ensure the intended commit
is on `master`, then open **Actions → Flatpak → Run workflow** and select
`master`. The workflow builds the selected branch; the
publishing job runs only for a manual run on `refs/heads/master` when
`FLATPAK_PUBLISH` is `true` and both architecture jobs succeed. Each
deployment includes both builds, signed repository metadata, and
AppStream catalogs for software centers. The `.flatpakref` and `.flatpakrepo`
links stay the same between deployments.

## Install a standalone CI bundle for testing

Before publishing is configured, download and unzip the matching `osmlin-flatpak-aarch64` or `osmlin-flatpak-x86_64` artifact from the [Flatpak workflow](../../.github/workflows/flatpak.yml). This install does not subscribe to the osmlin update repository. On Phosh, open osmlin from the app grid for tests that require access to the local seat.

```sh
flatpak remote-add --user --if-not-exists flathub \
    https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user --bundle "./osmlin-$(flatpak --default-arch).flatpak"
flatpak run io.github.marcin_fm.osmlin//development
```

Both ARM64 and AMD64 builds use desktop OpenGL 3.3; a compatible driver is required, including on phones. The bundle includes the native OsmAnd libraries and matching PROJ database. KDE Frameworks, Kirigami, and Qt come from the KDE 6.11 runtime.

## Build locally on AMD64

Use the native GitHub Actions workflow for ARM64 Flatpaks. For pre-release testing on the phone, use an ARM64 test RPM in Fedora Distrobox.

On an AMD64 host, add Flathub as above, then run `flatpak-builder` from a clean checkout: the manifest reads the current source tree. The top-level OsmAnd revisions match `scripts/prepare-native.sh`; the existing upstream build scripts still download their native dependencies during the build.

```sh
work=$(mktemp -d)
app=io.github.marcin_fm.osmlin
flatpak-builder --user --install-deps-from=flathub --default-branch=development \
    --state-dir="$work/state" --repo="$work/repo" "$work/build" \
    "packaging/flatpak/$app.json"
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$work/repo" "osmlin-$(flatpak --default-arch).flatpak" "$app" development
```

For repeated local builds, reuse the same `work` directory and the same
`--state-dir`, `--repo`, and build paths. For source iteration, keep a separate
persistent CMake build directory and prepared native dependencies in the KDE
SDK environment. A Distrobox also works as a development shell if it retains
those directories between runs. Keep signed updates on the manual CI workflow.

CI checks the installed architecture, application startup through `--version`, and the staged native libraries, PROJ database, desktop entry, and icon. Use the actual phone to verify map rendering, touch, GPS, and compass; successful access to a sensor from the host does not verify access from the Flatpak. Open the relevant menus and dialogs, touch-scroll each scrollable view to the bottom, and inspect icon contrast throughout.
