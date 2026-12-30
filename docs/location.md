# Location and privacy

**My location**, route guidance, trip recording, restored journeys, regional
map suggestions and some widgets can start the shared location feed. Panning
stops map following; it does not stop the feed. Suspend closes the session
when the login manager delivers its sleep notification. Wake starts a new
session if needed. On denial or service loss the app stops following, clears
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
Convert seconds and microseconds to UTC milliseconds. `MapLocation` checks
the 20-minute clock window on arrival, rejects regressions, and requires a
newer timestamp after sleep or loss. This does not expire a stationary marker
on a timer. The recorder separately accepts delayed provider callbacks under
its ordering and quality rules; explicit cache lookups never record. The
default recording limit is 50 m inclusive. Guidance requires reported error
below 50 m for measured progress; satellite provenance is unknown even when
the UI uses OsmAnd's “GPS” wording.

Compare OsmAnd's [provider selection and routing](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L213-L246),
[quality gate](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/OsmAndLocationProvider.java#L398-L405)
and [recording filter](https://github.com/osmandapp/OsmAnd/blob/1fcef0f7c09e9bb9fe72ee249bbda446334cbf4d/OsmAnd/src/net/osmand/plus/plugins/monitoring/SavingTrackHelper.java#L585-L610).
Android can distinguish providers and delay network fallback. Linux leaves
that choice to GeoClue. See [private bus tests](../tests/mapview/location/private-geoclue/README.md)
for reproducible synthetic checks.
