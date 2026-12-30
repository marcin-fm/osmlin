# Location and privacy

**My location**, route guidance, trip recording, restored journeys, regional
map suggestions and some widgets can start the shared location feed. Panning
stops map following; it does not stop the feed. Native installs close the
session on the login manager's sleep notification. Flatpak detects the
sleep interval **after resume**. Both restart an active feed and mark a
recording segment boundary. On denial or service loss the app stops following, clears
the current marker and pauses recording. Check system permissions and retry;
resume a paused recording explicitly. Search can still use the last known
device coordinate. Quitting releases the feed.

The OS chooses the source. GPS, network NMEA, Wi-Fi, cell, IP or a configured
static position may be available. The location service can make web requests
even with offline maps. Network identifiers, lookup providers and voluntary
data submission are governed by the system's [GeoClue configuration](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/data/geoclue.conf.in#L16-144).
osmlin does not scan networks or query a geolocation endpoint. Trip recording
stores positions locally and **Live monitoring**, when configured, can send
them to the selected server. Location diagnostics use age and accuracy ranges
and omit position coordinates and timestamps.

## Linux implementation

* Native desktop and Phosh: use the system bus, create a private
  [GeoClue client](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/interface/org.freedesktop.GeoClue2.Client.xml#L18-120),
  subscribe before `Start`, set `DesktopId=osmlin` (from `osmlin.desktop`)
  and `RequestedAccuracyLevel=8` (EXACT), and watch `Active`. Stop and delete
  the client on teardown. [Phosh](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/d9137a24c9152d606d6ff496d9725674b30fbed2/src/location-manager.c#L213-280)
  looks up the desktop entry and `X-Geoclue-Reason` when asked to authorize.
  The [service](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/src/gclue-service-client.c#L435-482)
  can cap accuracy, deny access or start without a prompt.
* Flatpak (`io.github.marcin_fm.osmlin`): use only the session bus
  [Location portal](https://github.com/flatpak/xdg-desktop-portal/blob/0340706c212713ed76c5303417dea4c6ebd8edca/data/org.freedesktop.portal.Location.xml#L37-L143).
  `CreateSession` requests **5** (portal EXACT). `Start` returns a request;
  its `Response` grants or refuses permission. Subscribe before starting and
  filter by session. The [portal](https://github.com/flatpak/xdg-desktop-portal/blob/0340706c212713ed76c5303417dea4c6ebd8edca/src/location.c#L563-L681)
  handles app identity and policy and can lower accuracy. A missing portal
  is an error. There is no direct GeoClue fallback inside the sandbox.
* This follows [GNOME Maps](https://github.com/GNOME/gnome-maps/blob/4954160b34b24f0e51127024c88cdf68cf664f8f/src/geoclue.js#L55-L108)
  and [libgeoclue's sandbox selection](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/libgeoclue/gclue-simple.c#L418-438).
  Qt still carries fixes to the app. In Qt 6.12.1
  [positioning preferences](https://github.com/qt/qtpositioning/blob/b0b491fa5883e18cbb22145f6c4f295f41f6e3be/src/positioning/qgeopositioninfosource.cpp#L277-L295)
  intersect with currently supported methods. The [GeoClue plugin](https://github.com/qt/qtpositioning/blob/b0b491fa5883e18cbb22145f6c4f295f41f6e3be/src/plugins/position/geoclue2/qgeopositioninfosource_geoclue2.cpp#L88-L349)
  maps a coarse-only start to STREET and can retain its running flag after
  failed `Start`. The [6.11.3 implementation](https://github.com/qt/qtpositioning/blob/d4c5189d77c13dd043e79289f819f924a11a2754/src/plugins/position/geoclue2/qgeopositioninfosource_geoclue2.cpp#L88-L349)
  has the same behavior. Using Qt D-Bus directly keeps EXACT eligible as
  availability changes and gives each retry a fresh session.

## Sleep in Flatpak

The [system bus proxy](https://github.com/flatpak/flatpak/blob/7f83d9ed987b3bc00aeff005cca4ff7df09f635a/common/flatpak-run-dbus.c#L350-L374)
[filters broadcasts](https://github.com/flatpak/xdg-dbus-proxy/blob/72b40c8f6d9d585cfbdb249690724f740d207087/flatpak-proxy.c#L2999-L3020).
The manifest grants no access to `org.freedesktop.login1`. The portal
[Inhibit monitor](https://github.com/flatpak/xdg-desktop-portal/blob/0340706c212713ed76c5303417dea4c6ebd8edca/data/org.freedesktop.portal.Inhibit.xml#L125-L152)
reports logout and screen saver state; neither identifies suspend.

While a portal feed is requested, osmlin compares Linux
[CLOCK_BOOTTIME and CLOCK_MONOTONIC](https://man7.org/linux/man-pages/man2/clock_gettime.2.html).
Only the first includes suspend. A rise of at least 100 ms in the difference
triggers a restart before forwarding a queued fix, or on a two-second timer
if the feed is silent. Wall clock corrections and an idle event loop do not
count. This cannot close the session before sleep or flush data in advance.
Repeated short sleeps may be observed together. Detection depends on both
clocks working and the application event loop running again. No additional
system bus permissions are needed.

## What a fix means

The [GeoClue locator](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/src/gclue-locator.c#L101-302)
selects among eligible sources, considering time, uncertainty and priority.
Both APIs default to zero distance and time thresholds. Neither guarantees
updates at a fixed rate or identifies a GPS fix. The requested level is a
ceiling; the [reported accuracy](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/interface/org.freedesktop.GeoClue2.Location.xml#L33-92)
is in metres. The map can display a coarse position and its uncertainty
circle. Satellite counts come from a separate Qt satellite source and may
be unavailable. Speed (m/s) and heading (degrees clockwise from north)
can be [derived by the service](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/src/gclue-location-source.c#L477-506).
Unknown motion and altitude stay absent; zero motion is valid.

The service timestamp is measurement or receipt time, potentially cached.
Convert seconds and microseconds to UTC milliseconds. GeoClue can
[report whole seconds](https://gitlab.freedesktop.org/geoclue/geoclue/-/blob/97df14726a95a06e0e3f1b3c9c4388ed1aff7e8c/src/gclue-service-location.c#L163-168).
`MapLocation` checks the 20-minute clock window on every arrival, rejects
regressions, and expires a silent marker at the same age. After wake, or
loss of an accepted fix, a replacement must be newer than the last fix
and from the recovery second or later. A recent cache at startup, a
same-second update, or an old position stamped anew by a service may be
indistinguishable from a measurement. Clock changes can affect this check.
The recorder separately accepts delayed provider callbacks under
its ordering and quality rules; explicit cache lookups never record. The
default recording limit is 50 m inclusive. Guidance requires reported error
below 50 m for measured progress; satellite provenance is unknown even when
the UI uses OsmAnd's “GPS” wording.

Compare OsmAnd's [provider selection and routing](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L213-L246),
[quality gate](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L398-L405)
and [recording filter](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/plugins/monitoring/SavingTrackHelper.java#L585-L610).
Android can distinguish providers and [delay network fallback](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L561-L569).
Its [12-second interval and 50 m threshold](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L94-L99)
inform a narrower display rule here:

* GeoClue already rejects unknown accuracy, older positions and many
  downgrades. Its 30-second priority lock depends on provider flags and
  accuracy below 20 m. A client cannot reproduce that decision from the
  exported fields. Both Linux paths reject missing or malformed accuracy.
* Show an initial coarse result immediately and accept a fresh upgrade.
  If a fix below 50 m is less than 12 seconds old and a new estimate of
  50 m or worse still contains that position in its uncertainty circle,
  hold the latest such estimate until the original 12 seconds elapse.
  The timer does not require another callback. Retain the original time
  and uncertainty of each position. Movement outside the circle, a fresh
  precise update, sleep or loss ends the hold. This bounds delay even
  when the user moves within a large circle.
* Deferred updates reach the recorder once, on arrival. They cannot advance
  measured guidance. A coarse fallback uses its own uncertainty; no previous
  precision is transferred to it. A user-configured radius can be hidden
  and snapped positions suppress it.

See [private bus tests](../tests/mapview/location/private-geoclue/README.md)
for reproducible synthetic checks.
