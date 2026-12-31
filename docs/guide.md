# osmlin user and developer guide

Offline catalog region navigation uses OsmAnd's native `regions.ocbf` data. Place the
file in the map directory as `regions.ocbf`, or set `OSMLIN_REGIONS_FILE` to its
path. OsmAnd obtains the production file from
`https://builder.osmand.net/basemap/regions.ocbf`. If it is unavailable or cannot
be read, the catalog remains a flat list; filtering always searches the full catalog.

osmlin is a Linux port of OsmAnd for Android for desktop computers and Phosh phones. The application uses Qt 6 and Kirigami and reuses the upstream C++ core.

Open local OsmAnd `.obf` maps or install a region from **Offline maps**. Use **Updates** to replace installed regions individually or all at once. The map and camera are restored when you relaunch. You can pan by dragging and zoom with the wheel, a pinch gesture, or the on-screen buttons. **Search** finds streets, house numbers, and named points of interest in the opened maps. Enter the house number, street, and settlement together, or browse them from the **Address** tab.

In **Search → Categories**, choose **New POI filter** to select categories or individual types and optionally restrict results by name, opening hours, or attributes such as wheelchair accessibility. Saved filters can be edited or removed from the same list.

The **Download** tab also offers roads-only, contour, and Wikipedia maps. With a standard map and a contour map installed, choose a contour display zoom under **Configure map → Terrain**. With a Wikipedia map installed, use the Wikipedia category in **Search**, open a result, and tap **Wikipedia** to read the local article and switch among its available languages.

In **Configure map → Map appearance**, select a built-in OsmAnd map style or import a local `.render.xml` style, then adjust map magnification and text size for the current profile. Under **Terrain overlay**, open local single-band elevation GeoTIFFs in Web Mercator (EPSG:3857) and select hillshade, slope, or altitude colors.

Enable the Panoramax or Mapillary plugin to show street imagery in **Configure map**. Panoramax settings accept a contributor account ID, date range and panorama-only filter; Mapillary supports dates and panoramas and requires `OSMLIN_MAPILLARY_ACCESS_TOKEN`. Tile caches are memory-only and can be cleared in the provider settings. Picture navigation is limited to matching pictures in the currently loaded tiles; Panoramax photos open in the external viewer.

Under **Configure map → Map source** or **Raster layers**, choose a tile source from the online catalog or open a local OsmAnd `.sqlitedb` or directory of saved tiles. The chosen source is retained for the primary map, overlay, and underlay independently.

Use **Travel guides** to open local OsmAnd `.travel.obf` books and browse nearby or named articles. Where a book supplies multiple languages, you can switch between them. Saved articles remain readable after their book is removed. From an article, find the regional standard or Wikipedia map in **Offline maps**; regional boundaries select matching downloads when available.

**Plan a route** calculates offline car, bicycle, and walking routes: tap a start and destination, then open **Directions** for the turn list. With multiple intermediate stops, use **Sort stops** to shorten the route while keeping the destination fixed. Use the gear button to change **Route options**, such as avoiding toll roads for cars. Hold a point on the map and choose **Avoid this road** to exclude a specific road; reopen **Route options → Avoided roads** to remove it. Route preferences and avoided roads are saved per profile. **Start navigation** displays the next turn and remaining distance. Enable **Simulate navigation** in **Route options** to preview a route without a location signal. With a speech engine installed, osmlin also announces turns; **Mute** is saved per travel profile.

Downloaded Android recorded voice packages can be selected in Route options. Supported packages play turns, consecutive maneuvers, roundabouts, arrivals, and selected alerts. Prompts a package cannot play, unsupported nautical units, and playback failures fall back to text-to-speech. An active screen reader receives the text announcement instead.

In the measurement editor, tap **Straight line** to choose an offline routing profile for new points, the entire route, or either side of the selected point. A saved snapped GPX retains its control points and turn instructions. If a leg cannot be routed with the open maps, adjust the points or switch that leg to a straight line.

In **Route options**, choose **Auto (Fastest available)**, **Standard only**, or **Fast only** for car and bicycle routing. Fast routing needs compatible data in the opened maps. Use Auto or Standard when the route has explicitly avoided roads.
**Consider temporary limitations** uses the current local time for conditional road restrictions and is enabled by default for each offline routing profile.

Open an OsmAnd `https://osmand.net/map/navigate?…` link by passing it as a quoted argument to `osmlin`. The link can include a start, destination, ordered via points, and a travel profile. When the start is omitted, osmlin uses your location or lets you tap a start on the map. Routing parameters in a link update that profile’s saved route options.

Under **Search → History → History settings**, pause recording or clear saved places. Pausing hides existing history and keeps it available when recording resumes.

During navigation, osmlin uses the matched road’s directional speed limit from the offline map. The sign appears when your speed exceeds the limit by more than 5 km/h by default. Enable **Always show speed limit** in **Route options** to show known limits at any speed, including when following your location without a route.

Choose **Public transport** in the route profile picker for an offline transit itinerary. Use **Route options** to limit transfers or avoid a mode such as buses or ferries. **Directions** shows boarding and alighting stops and walking links. Walking links use offline pedestrian routing where available; the itinerary labels straight-line fallback links as estimated. Choose an alternative when available, or select **Show on map** to fit the itinerary on the map.

Use **My location** to show your current position and follow it. Dragging the map turns off following; tap **My location** again to return. Enable location services on the desktop or phone. Native installs need GeoClue and `osmlin.desktop`; Flatpak uses the desktop Location portal. If access was denied, check system permissions and tap **My location** again. A position may come from GPS, Wi-Fi, mobile networks or your IP address. Even with offline maps, the system location service may use the network. See [Location and privacy](location.md).

Twist with two fingers to rotate the map. Slide two fingers vertically to tilt, or tap **3D** to switch between flat and tilted views. Orientation and tilt are saved per profile. Tap the compass to reset north, double-tap to cycle orientation modes, or hold to pick one. You can also choose **Rotate map to** under **App profiles**. Compass direction requires a compass exposed to Qt Sensors.

Hold or right-click a point on the map to open its place panel. The panel also opens from search and favorites. Use it to copy coordinates, add a favorite, or get directions to or from the point.

App profiles → Coordinate formats controls the order of built-in formats and projected EPSG coordinate systems. The first is used in the place panel. Search accepts latitude and longitude, UTM, MGRS, full Plus Codes, Swiss Grid, Maidenhead locators, and `EPSG:3857 111319.49, 111325.14`-style queries. Use **Coordinates** on the Search tab to choose a projection and enter easting and northing separately.

Configure map → **Coordinates grid** shows the native map grid. Choose an angular format, UTM, MGRS, Plus Codes, Maidenhead, a Swiss grid or a compatible projected coordinate system from the offline EPSG catalog. Set the zoom range, colors and label placement per profile.

App profiles → **Configure widgets** offers map-center and current-location coordinate readouts. Each can follow the profile’s primary format or use an override. Tap a readout to copy its coordinates.

From the place panel, save a **Parking position** with or without a time limit. Reopen it from the main menu to see the pickup time and live remaining or overdue time, or remove it. For timed parking, save an optional `.ics` reminder and import it into your calendar for a pickup alert.

Use **OpenStreetMap notes** in the main menu to display nearby notes and read their comments. Tap a note to draft a comment, closure, or reopening. To draft a new note, hold a point on the map and choose **Open an OSM note**. Open the saved draft and choose **Publish anonymously**, or sign in to publish from your account. Comments, closures, and reopenings require sign-in.

OpenStreetMap sign-in uses Qt NetworkAuth 6.9 or later (`qt6-qtnetworkauth-devel` on Fedora). Register a public OpenStreetMap OAuth 2 application with `http://127.0.0.1/osmlin/oauth` as its redirect URI and permissions to modify notes, edit the map, and upload traces (`write_notes`, `write_api`, `write_gpx`). Set `OSMLIN_OSM_CLIENT_ID` to its client ID when launching `build/osmlin`. The app opens sign-in in your browser and keeps the access token for the current session.

Use **Weather** in the main menu to download a GFS or ECMWF forecast for the area around the map center, or open an existing OsmAnd `.tifsqlite` file. Choose a forecast time and map layer. The active forecast is available offline and reopens on startup; keep any file opened from outside osmlin in place.

Use **Favorites → Export GPX…** to save the complete favorites library, including group metadata. In **Map markers**, choose **Favorite groups** or **Track waypoints** to display linked markers. You can select categories for each GPX file, including files that contain only waypoints. Marking a linked marker as passed or restoring it also updates the source GPX.

Use **Backup and restore** in the main menu to transfer favorites, saved GPX tracks, smart folders, app profiles, search history and custom map styles in OsmAnd’s `.osf` format. Select the categories to transfer. Import keeps existing items; a conflicting style stops the import without replacing it. Restart to load restored styles. Search history retains its latest matching entry. Smart folders that use filters osmlin cannot apply are kept for re-export. Search history imports place names, addresses, coordinates, times and standard frequency intervals; other Android history metadata is not retained.

Restore maps and custom styles separately from other backup categories. This avoids
mixing the resource recovery journal with stores that have independent commit
operations; select the remaining categories in a second import.

In **Tracks**, use **Folders** to organize GPX files in nested folders. Import adds GPX, KML, or KMZ files to the open folder; KML and KMZ are converted to GPX. Use **Sort by** to order each folder by name, date, distance, duration, or proximity. **Nearest to current location** uses the map center until a location fix is available. OsmAnd backups retain the folder structure of saved tracks.

Use **Filter tracks** to search by name, folder, date, distance, duration, altitude, map visibility, or waypoints. Save the filters as a smart folder to see matching tracks as your library changes. Deleting a smart folder keeps its tracks.

Open **On map** in Tracks to review displayed tracks or choose from the whole library. **Show tracks on map** in a folder or within the filter results preselects those tracks. Changes take effect when you choose **Apply**.

In **Map markers**, use **Sort by** to reorder active markers by name, distance, or date added. **Save as new track** saves the active markers in their current order as GPX waypoints and opens the file in Tracks.

**Trip recording** saves location fixes as a GPX track. You can start a new segment, save and continue, or change the recording interval and location filters per profile. An unfinished recording is recovered paused on the next launch. **Tracks** manages saved and imported GPX tracks. Open a track to see its statistics and waypoints, show it on the map, change its color and width, or get directions along it. **Join segments** draws links between separate sections and includes those gaps in the statistics without changing the GPX file. **Analyze track** displays elevation, slope and speed where the GPX has enough data. Touch the chart and choose **Show point on map** to locate the selected sample. **Split interval** divides the track by distance, time, or slope; tap a result to see its start on the map. Rename and delete tracks from the overview or export the original GPX from the list. **Configure map** offers day, night, and app-theme colors, plus controls for details like road surfaces and POI labels.

Enable **External sensors** in **Plugins** to connect Bluetooth Low Energy heart-rate, cycling speed and cadence, or running speed and cadence sensors, or listen for a nearby ANT+ heart-rate strap through a supported USB adapter. Scan for a sensor, select it, and use **Connect saved sensor** to reconnect later. The active profile controls whether heart rate, sensor speed and distance, and cadence are included in trip recordings. Bluetooth uses Qt Bluetooth and BlueZ. ANT+ heart rate requires libusb at build time (`libusb1-devel` on Fedora), a Dynastream ANT USB2 or USB-m adapter, and permission to open the adapter; ANT+ running and cycling sensors are not yet supported.

## Build and run

When `patches/native` or the pinned core revision changes, configure in a fresh
build directory. The preparation script reuses existing native sources, so an
incremental build can retain headers from the previous patch set.

Keep the `OsmAnd-core`, `OsmAnd-core-legacy`, `OsmAnd-build`, and `OsmAnd-resources` checkouts alongside `osmlin`, or point `-DOSMAND_UPSTREAM` at the directory containing them. The build prepares patched copies in `build/native`; it needs the upstream revisions named in `scripts/prepare-native.sh` and internet access on its first run to fetch the core dependencies.

You need CMake, Ninja, a C++17 compiler, the `sqlite3` command, Qt 6 Quick, OpenGL, Multimedia, Positioning, Sensors, Bluetooth, SQL (with QSQLite), TextToSpeech, and Core5Compat, KDE Frameworks ColorScheme and Config, plus Kirigami 6 at runtime, desktop OpenGL/EGL and GLU, and libarchive. On Fedora, install `sqlite`, `qt6-qtbase-devel`, `qt6-qtdeclarative-devel`, `qt6-qtmultimedia-devel`, `qt6-qtpositioning-devel`, `qt6-qtsensors-devel`, `qt6-qtconnectivity-devel`, `qt6-qtspeech-devel`, `qt6-qt5compat-devel`, `kf6-kcolorscheme-devel`, `kf6-kconfig-devel`, `kf6-kirigami`, `libglvnd-devel`, `mesa-libGLU-devel`, `libarchive-devel`, and `zlib-ng-compat-devel` alongside the build tools. Use `qt6-qtwayland` for native Wayland and `bluez` for Bluetooth sensors. Install `qt6-qtspeech-speechd` with a configured Speech Dispatcher voice, or `qt6-qtspeech-flite`, for spoken directions.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build --target osmlin
./build/osmlin /path/to/region.obf
```

GCC is the preferred development compiler; use a separate build directory when
testing Clang. A persistent compiler cache can avoid recompilation across builds
with matching compilers and flags, but its size should be bounded to available
disk space. Changing compilers or build flags requires separate cache entries.

You can also launch without a path and choose **Open maps…**. Extract any downloaded `.obf.zip` before opening it.

On non-KDE desktops, the Flatpak uses Breeze controls and follows the desktop's
light/dark preference with the shipped Breeze color schemes. Native Phosh builds
instead apply a palette workaround when the initial Qt palette is light; if it
is dark, palette handling is left to the platform. An explicit Qt Quick style,
configuration file, platform theme, or palette takes precedence. Set
`OSMLIN_FOLLOW_SYSTEM_PALETTE=0` to disable this automatic handling.

For design work, GUI tests, previews and screenshots, always check **KDE
Breeze (light) and Breeze Dark**. On Fedora the RPM requires `qqc2-breeze-style`
and `plasma-breeze-common`; install both for an unpackaged build. In separate
sessions with matching data and no Qt style overrides, run:

```sh
OSMLIN_BREEZE_PREVIEW=light osmlin
OSMLIN_BREEZE_PREVIEW=dark osmlin
```

For phone layouts use `QT_QUICK_CONTROLS_MOBILE=1` and a phone-sized viewport;
leave it unset on desktop. [Verify the effective theme](#verify-the-effective-theme)
before using the results. Compare the same page and control states, scroll each
menu and dialog to the end and check the icons. Keep Android references native.

Maps downloaded through **Offline maps** are loaded together. The **Local** tab can back up a map to take it offline, restore it, or delete either copy.
If you move the build or run it on another machine with compatible Qt/Kirigami and system libraries, keep `osmlin`, `core/libOsmAndCore_shared.so`, `resources/libOsmAndCore_ResourcesBundle_shared.so`, and `resources/proj/proj.db` together in the same directory layout.

For a staged install without modifying the system, run `cmake --install build --prefix /path/to/staging-prefix`. The prefix contains the executable, its native core and resource bundle, PROJ data, desktop launcher, icon and MIME definitions. It does not bundle Qt, Kirigami, their QML modules or platform plugins, graphics drivers, libarchive, zlib, or other system dependencies: a distributor must provide compatible runtime packages. System-wide MIME and icon caches are managed by the distributor, not by this install command.

### Development Flatpak

The [development Flatpak](../packaging/flatpak/README.md) provides signed updates for
ARM64 and AMD64. See its installation guide for GNOME Software and terminal
instructions, and for local builds.

### Fedora RPM package

The CMake RPM generator builds a native-architecture package from an already
built tree. Install Fedora's `rpm-build` and `cmake` packaging tools, then run:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --target osmlin
cpack --config build/CPackConfig.cmake -G RPM -B /path/to/package-output
```

Build on the
target architecture with compatible distribution libraries; the generator does
not cross-compile or bundle Qt/Kirigami. RPM automatically records ELF library
dependencies, while the package declares QML, Wayland and icon/MIME runtime
dependencies explicitly. Location additionally needs GeoClue, Bluetooth needs
BlueZ, and speech needs a Qt speech backend and configured voice. A session
and GPU driver supporting desktop OpenGL 3.3 is required, including on Phosh.
Desktop environments and distribution package triggers maintain MIME and icon
caches; package creation does not update the host caches.

To check an isolated build and staging prefix without installing a package on
the host, run `bash scripts/test-staged-install.sh /absolute/path/to/build
/absolute/path/to/empty-test-directory`. This checks the Runtime component,
metadata, executable-relative files, and reinstallation without changing
sentinel user data. It does not replace an RPM transaction, GUI, phone,
architecture, or graphics-driver test. The test directory must be disposable;
the script refuses a nonempty directory.

Settings and user files are stored using Qt's standard user configuration and application-data locations, outside the installation prefix. Replacing or removing the installed files does not remove that user data. Preserve those locations during upgrades; an external data directory configured by a user must also be retained. No package-manager uninstall or migration behavior is implemented here.

The launcher accepts local OBF, travel OBF, GPX, KML, KMZ and OSF files and `geo:` links. OsmAnd navigation links may be passed explicitly as described above; the desktop entry deliberately does not claim all HTTP or HTTPS links. Unsupported remote URLs and file types are rejected rather than opened as maps. Opening GPX, KML or KMZ imports a GPX copy into the track library; opening an OSF presents the backup chooser before import.

## Tests

For feature ownership, code boundaries, and safe refactoring, see the
[code organization guide](code-organization.md).

Use the test launcher to discover cases, run a feature, or run the promotion gate:

```sh
scripts/test list
scripts/test --build-first case searchesCoordinates:origin
scripts/test feature search
scripts/test suite poi-filter-rules
scripts/test gate
```

`scripts/test list` discovers every registered suite and runs each QtTest
executable with `-datatags`. Build every registered QtTest executable first,
for example with `cmake --build build`. If any is missing, discovery fails and
the launcher produces no trustworthy partial inventory. For test changes, save
list output from the before and after trees and compare suite, function, and
data-row selectors. Review removed assertions for surviving coverage under
equivalent preconditions; discovery output alone does not establish assertion
equivalence.

`suite` runs every runtime-discovered QtTest function and data row in the
exact CTest-registered suite, with the same per-batch audit and fixture checks.
Only that suite's executable must be built, for example
`cmake --build build --target osmlin-poi-filter-test` before the command above.
An unknown, non-QtTest, missing, or invalid suite fails. Unlike `list`,
`case` and `gate`, this mode does not discover other suites. A `feature` run
discovers `map-view` and suites with the matching CTest feature label only
(plus unlabeled suites for an empty feature name); `map-view` ownership is
still validated in full.
For `map-view`, `tests/MapViewTest.h` declares the QtTest run order across
feature implementations in `tests/mapview/`.
For `suite map-view`, the launcher still validates GUI feature ownership and
groups cases by feature. It is not a substitute for the full gate.
`--build-first` still builds the default targets; omit it for a targeted build.

The coordinate case runs without Weston. The launcher starts a private display
for touch tests and creates a separate home and XDG directories for each test
group. It saves logs, QtTest XML, screenshots and an `audit.json` summary under
`build/test-artifacts` by default. Use `--artifacts` to choose another location
or `--build-dir` to select a different configured build.
Use `--batch-size N` to limit the number of cases in each feature group when
native and graphics resources accumulate, or `--order isolated` to run each
case in its own process for diagnosis.
`--parallel-reviewed` additionally overlaps a small whitelist of independent
GUI case pairs, each with its own display and writable environment. All other
cases, including synthetic audio and process tests, remain exclusive. Use it
with `--batch-size 4` to bound the remaining GUI batches on constrained hosts.
`--shared-qml-cache` reuses Qt's compiled QML cache between batches within
one invocation. The cache starts empty and remains in that invocation's
artifact directory; application home, data, config, and other caches remain
private to each batch. Omit the option for cold-cache diagnosis.

The full gate requires `OSMLIN_REGIONS_FILE` (the OsmAnd `regions.ocbf`),
`OSMLIN_TEST_MONACO` (the standard Monaco map), `OSMLIN_TEST_CONTOURS`, and
`OSMLIN_TEST_WIKIPEDIA` (the Monaco contour and Wikipedia OBFs). The launcher
uses the same regions fixture to test downloading boundaries unless
`OSMLIN_TEST_REGIONS` specifies another fixture. The first-run restart case runs
in two processes with private shared settings and maps, and saves logs and XML
for both phases. The gate also runs the synthetic microphone and OAuth tests,
requiring the audio tools below and Qt NetworkAuth 6.9 or later.

With testing enabled, build all targets before running the registered CTest
suites on a private headless display. Install Weston, Qt's Wayland runtime,
and the audio tools listed below.

```sh
cmake --build build
bash scripts/test-headless.sh build
```

The unfiltered CTest run includes `map-view` and feature-owned GUI suites. Direct
`bash scripts/test-headless.sh build --map-test` runs only `map-view`; it does not
include those separate suites. Select a GUI suite directly, for example
`bash scripts/test-headless.sh build --executable build/osmlin-map-test --suite editing-gui`,
or use the launcher to run one suite or all cases owned by a feature:
`scripts/test suite editing-gui` or `scripts/test feature editing`. The same
selection works for `help-gui`/`help`, `raster-gui`/`map`, `imagery-gui`/`imagery`,
`astronomy-gui`/`astronomy`, and `weather-gui`/`weather`. This includes
`webClientReplyLifetimeLoopback`, which is no longer selected by `--map-test`.
Profile archive GUI cases can be selected with `scripts/test suite profile-archive-gui`.

The tests load the Kirigami window with upstream `.obf` fixtures and exercise mouse and multitouch input, including map updates, backups, restores, and delete confirmation. The download tests cover date matching, cancellation, preserving existing maps on failed updates, and conflicting local copies. Set `OSMLIN_TEST_MAP` to use another local `.obf` for general map tests, and `OSMLIN_TEST_SCREENSHOTS` to an existing directory to save desktop and phone-size captures.

#### Verify the effective theme

Run each affected GUI test with both preview settings. This initial check
compares the application palette with KDE's installed scheme and checks map
day and night behavior:

```sh
OSMLIN_BREEZE_PREVIEW=light scripts/test case previewAppTheme
OSMLIN_BREEZE_PREVIEW=dark scripts/test case previewAppTheme
```

Check the process that draws the UI as well. After the window loads, use a
debugger or test probe to verify:

* `QQuickStyle::name()` is `org.kde.breeze`. With `QML_IMPORT_TRACE=1`, confirm
  that a Qt Quick Controls Button resolves to `org/kde/breeze/Button.qml`.
* `qApp->property("KDE_COLOR_SCHEME_PATH")` points to `BreezeLight.colors` or
  `BreezeDark.colors`, [the owned scheme](../src/desktop/EffectiveColorScheme.h)
  matches, and `QIcon::themeName()` is `breeze` or `breeze-dark`. The platform
  color hint can be unknown.
* Compare Qt's active Window, WindowText and Highlight colors with the installed
  scheme and Kirigami's background, text and highlight in the Window color set.
  Use an item attached to that window.

If a style falls back or a check is missing, record the failure, correct the
environment and repeat both runs before using screenshots or making design
decisions. Verify test fixtures separately from the app. If an app diagnostic
exits after capturing a screenshot, remove the capture and exit steps before
using it in QtTest. Check the live test window and let QtTest finish every
case, report failures and exit normally. Keep tests of portal and automatic
palette handling in their required environments.

For the contour and offline Wikipedia integration tests, set `OSMLIN_TEST_MONACO` to the standard Monaco OBF and `OSMLIN_TEST_CONTOURS` and `OSMLIN_TEST_WIKIPEDIA` to its downloaded contour and Wikipedia OBFs.

For the microphone capture test, run `bash scripts/test-audio-headless.sh build` with `dbus-run-session`, PipeWire, `pipewire-pulse`, WirePlumber, and `pactl` installed. It creates a private synthetic microphone and runs the same suite under headless Wayland.

The renderer uses desktop OpenGL 3.3, including on Wayland and Phosh. Devices supporting only OpenGL ES cannot currently run the map renderer. The phone-size tests run in headless Weston.

### Background live map updates

`osmlin --check-due-live-updates` checks the schedules configured in Offline Maps
without opening a window. It uses the same app data and network preferences. If
another osmlin instance owns the storage lock, that instance handles its own checks.

The packaged systemd user timer is opt-in. Enable it with
`systemctl --user enable --now osmlin-live-updates.timer` and disable it with
`systemctl --user disable --now osmlin-live-updates.timer`. It checks every
15 minutes while the user manager runs; each region keeps its own update and retry
schedule. For an executable outside systemd’s standard search path, override
`ExecStart` in a user service drop-in with the installed executable’s absolute path.
Nothing enables the timer automatically. The user manager must be running; missed
calendar events are caught up when it starts again. Checks that fail return a
nonzero service status and retain their scheduled retry; inspect them with
`systemctl --user status osmlin-live-updates.service` and the user journal.
An unavailable storage location or a storage lock held by another instance also
produces a nonzero status. Running the app normally continues to check its own
schedules independently of whether the background timer is enabled.

## Upstream

The map provider setup and gesture anchoring are based on OsmAnd for Android's [`MapRendererContext.java`](https://github.com/osmandapp/OsmAnd/blob/5bfbc7375d90f224c4f87099ba6bb23ad0286208/OsmAnd/src/net/osmand/core/android/MapRendererContext.java) and [`OsmandMapTileView.java`](https://github.com/osmandapp/OsmAnd/blob/5bfbc7375d90f224c4f87099ba6bb23ad0286208/OsmAnd/src/net/osmand/plus/views/OsmandMapTileView.java). See the upstream [license](https://github.com/osmandapp/OsmAnd/blob/master/LICENSE) and [authors](https://github.com/osmandapp/OsmAnd/blob/master/AUTHORS.md).
