# OsmAnd → osmlin: remaining functionality

A living source-port checklist for desktop Linux and Phosh. Unchecked items are missing or incomplete; checked items retain the record of what has landed. Check the current source before starting a task: the port is moving in parallel. Links point to the Android implementation and the closest osmlin code where useful.

Add discoveries under the relevant branch and split broad work into concrete, independently deliverable outcomes. Tick completed leaves in place, keep unfinished siblings open, and tick a parent once all its children are complete.

Finish actionable source-port workflows before starting visual parity. Keep items that require external access or hardware open.

## Setup, storage and help

- [x] **Port first-run setup** — Android [first-use wizard](../OsmAnd/OsmAnd/src/net/osmand/plus/firstusage/); osmlin [startup](src/main.cpp).
  - [x] Help the user get an initial offline map.
    - [x] Offer a regional map based on the user's location when permitted.
    - [x] Allow manual region selection without a location fix.
    - [x] Allow skipping setup.
    - [x] Continue to the map while an initial download is running.
    - [x] Show download progress in first-run setup.
    - [x] Allow cancellation from first-run setup.
  - [x] Offer local and cloud restore before choosing the first map.
  - [x] Offer storage selection before a large download.
  - [x] Preserve direct map opening and startup without a network connection.
    - [x] Open an already installed offline map directly from first-run setup.
- [ ] **Port data-location controls** — Android [data storage](../OsmAnd/OsmAnd/src/net/osmand/plus/settings/datastorage/), [media storage](../OsmAnd/OsmAnd/src/net/osmand/plus/settings/mediastorage/).
  - [ ] Choose a persistent location, including removable storage where supported.
  - [x] Migrate existing data to the chosen location.
    - [x] Copy installed maps, retain the original files, and reopen the new location after restart.
    - [x] Cancel a copy without removing the original files.
    - [x] Verify progress and cancellation from the storage settings screen.
    - [x] Recover from insufficient space, inaccessible destinations and interrupted moves.
    - [x] Reopen installed maps, tracks, favorites and plugin resources after restart.
  - [x] Select and migrate a separate media-note location while preserving library references.
- [x] **Provide in-app help** — Android [help screens](../OsmAnd/OsmAnd/src/net/osmand/plus/help/).
  - [x] Make help discoverable and its topics browsable and searchable.
  - [x] Open topic links and handle unavailable network content.
    - [x] Reopen cached help topics when the network is unavailable.
    - [x] Resolve local topic anchors and reject unsafe links in the cached reader.
    - [x] Verify topic-link navigation and offline fallback from the help screen.

## Navigation

- [ ] **Complete route editing** — Android [route preparation](../OsmAnd/OsmAnd/src/net/osmand/plus/routepreparationmenu/); osmlin [RoutePlanner](src/routing/RoutePlanner.cpp), [route controls](qml/Main.qml).
  - [x] Stage waypoint changes separately from the active route.
    - [x] Apply reordered, added and removed stops together.
    - [x] Cancel edits without changing the existing destination or route.
    - [x] Preserve intermediates when replacing the start or destination.
  - [x] Finish stop optimization edge cases.
    - [x] Use the first intermediate as the origin if there is neither an explicit start nor a location fix.
    - [x] Defer recalculation until a start is available; keep the final destination fixed.
  - [x] Complete Android route-provider choices and alternatives beyond the existing offline routing implementation — [Android online routing](../OsmAnd/OsmAnd/src/net/osmand/plus/onlinerouting/), [RouteProvider](src/routing/RouteProvider.cpp).
    - [x] Configure and persist OSRM, GraphHopper, OpenRouteService, and GPX routing providers; select OSRM alternatives and fall back to offline routing.
    - [x] Verify online GPX road approximation against an offline map.
- [ ] **Finish guidance interactions** — Android [RoutingHelper](../OsmAnd/OsmAnd/src/net/osmand/plus/routing/RoutingHelper.java), [VoiceRouter](../OsmAnd/OsmAnd/src/net/osmand/plus/routing/VoiceRouter.java); osmlin [RouteProgress](src/routing/RouteProgress.cpp), [RouteAnnouncements](src/routing/RouteAnnouncements.cpp).
  - [x] Complete arrival and continuation actions for intermediate and final destinations.
  - [x] Preview maneuvers from the directions list.
    - [x] Show the maneuver's expected time.
    - [x] Center the map on the selected maneuver without changing the zoom.
  - [ ] Fill remaining per-profile spoken alert categories, thresholds and timing, including road warnings and speeding.
    - [x] Configure and retain supported spoken warning categories and speed-limit tolerance independently by profile.
    - [x] Delay repeated speeding warnings and suppress duplicate road warnings and muted speech.
  - [x] Restore navigation across restart.
    - [x] Resume a saved destination using its saved routing profile once a position fix is available.
    - [x] Restore the selected GPX and its guidance state in supported cases.
      - [x] Restore the selected segment or route, direction, connection options, and pause state.
      - [x] Preserve remaining progress and recover from a missing or invalid GPX with retry or destination fallback.
- [ ] **Extend transit and GPX navigation** — [Android transport](../OsmAnd/OsmAnd/src/net/osmand/plus/transport/), [RoutePlanner](src/routing/RoutePlanner.cpp), [TransportStopPage](qml/transport/TransportStopPage.qml).
  - [x] Complete transit itinerary details.
    - [x] Show transfer counts and available service intervals.
    - [x] Open an individual leg on the map and return to the same itinerary.
  - [ ] Fill remaining GPX-following options, including route joining, segment gaps and waypoint behavior.
    - [x] Choose the original track or a recalculated route when reversing an attached route.
    - [x] Show and dismiss followed-track waypoints along the route independently of favorites and POIs.

## Search and place details

- [ ] **Extend quick search** — Android [search](../OsmAnd/OsmAnd/src/net/osmand/plus/search/); osmlin [MapSearch](src/search/MapSearch.cpp), [SearchPage](qml/search/SearchPage.qml).
  - [x] Add Android-style recent POI filters alongside saved filters, including ordering and removal.
    - [x] Clear place history and recent filters together without losing either if a save fails.
  - [ ] Fill remaining search result details and actions.
    - [x] Search saved favorites by name and select them from the results.
    - [x] Show alternate names and related offline articles where supplied by the data.
    - [x] Preserve context when opening linked Wikipedia or travel articles.
  - [ ] Complete remaining Android search behavior for expanding the search area, ranking and result types.
    - [x] Expand offline named address, city and postcode searches and reset the search radius when the query changes.
    - [x] Retrieve matching places by alternate name as well as ranking candidates already found.
- [ ] **Complete place actions** — Android [map context menu](../OsmAnd/OsmAnd/src/net/osmand/plus/mapcontextmenu/); osmlin [PlacePanel](qml/map/PlacePanel.qml).
  - [ ] Add missing place-specific actions and related content without duplicating existing coordinates, favorites or directions actions.
    - [ ] Copy displayed POI name and alternate-name rows by holding the row, as with other amenity details.
    - [x] Copy a place’s contact details by holding the contact row.
    - [x] Copy a POI’s displayed opening hours by holding the opening-hours row.
    - [x] Copy POI opening hours with a named, keyboard-accessible button.
    - [x] Copy a named place's name from the share dialog.
    - [x] Copy a saved favorite's address from the share dialog.
    - [x] Copy a full offline search address from the share dialog.
    - [x] Copy coordinates in the selected primary format from the share dialog.
    - [x] Preserve the place name and map zoom in a shared geo link.
  - [x] Keep stale history entries and deleted source objects from opening misleading place details.

## Map, resources and widgets

- [ ] **Complete map configuration** — Android [configure map](../OsmAnd/OsmAnd/src/net/osmand/plus/configmap/); osmlin [ConfigureMapPage](qml/map/ConfigureMapPage.qml), [MapRenderAttributes](src/map/MapRenderAttributes.cpp).
  - [ ] Finish Android-style preview and Apply/Cancel behavior for map appearance settings.
    - [x] Preview map mode and apply or cancel the selection.
    - [x] Preview map style, magnification and text scale and apply or cancel the selection.
    - [x] Restore terrain palette, opacity and zoom limits when canceling a preview.
  - [ ] Match Android's appearance and layout of the configuration previews and controls (visual parity).
  - [ ] Complete terrain appearance.
    - [x] Discover user-installed, mode-specific terrain palettes alongside bundled defaults.
    - [x] Store selected palettes and zoom limits independently by profile and terrain mode.
    - [ ] Adjust hillshade sun angle and azimuth as in Android.
  - [ ] Fill remaining route, POI, transport and map-detail layer controls.
    - [x] Select POIs displayed by custom filters and toggle their rendered labels per profile.
    - [x] Hide transport layers without discarding the selected stops and transport settings.
    - [x] Save native route symbol class selections and retain raster layer composition across restarts.
- [ ] **Complete offline data management** — Android [downloads](../OsmAnd/OsmAnd/src/net/osmand/plus/download/), [DownloadValidationManager](../OsmAnd/OsmAnd/src/net/osmand/plus/download/DownloadValidationManager.java); osmlin [MapDownloads](src/offline-maps/MapDownloads.cpp), [OfflineMapsPage](qml/offline-maps/OfflineMapsPage.qml).
  - [ ] Fill any remaining Android storage and download safeguards.
    - [x] Account for both compressed download and expanded archive space.
    - [x] Preserve the installed map when an update archive is corrupt or storage is insufficient.
    - [x] Confirm cancellation of an active download before stopping it.
    - [x] Cancel an in-progress update without changing the installed map.
    - [x] Reject a batch when aggregate archive and installation space is insufficient.
    - [x] Confirm manual map downloads on metered or cellular connections.
  - [ ] Complete remaining live update scheduling and network-policy behavior — [LiveUpdateSchedule](src/offline-maps/LiveUpdateSchedule.cpp).
    - [x] Retry each region when scheduled Wi-Fi-only updates are blocked, and allow manual checks.
    - [x] Stop a scheduled download if Wi-Fi is lost after retrieving the update index.
    - [x] Run due checks without starting a window, using the same installed maps, preferences and retry state.
    - [x] Run due checks from an opt-in Linux user timer while the app is closed, including catch-up after downtime.
    - [x] Show the last successful check and the next scheduled check for each map.
    - [x] Pause all automatic checks without discarding map schedules or disabling manual checks.
  - [x] Restore download browsing and let the user retry a failed manual download after restart.
    - [x] Retry a failed manual download after restart.
    - [x] Restore the previous catalog region after restart.
  - [ ] Complete Android resource types and management actions not yet supported by the catalog.
    - [x] Install and manage downloadable terrain, raster, font, and star resources.
    - [x] Install and manage downloadable GPX tracks without overwriting local edits or losing linked markers.
    - [ ] Back up and restore GPX tracks together with their linked markers, including collision and recovery handling; backup currently refuses to move a linked track.
    - [x] Install and manage regional forecast packages, including safe replacement of an open forecast.
    - [ ] Complete recorded navigation prompts.
      - [x] Install recorded-voice packages, persist the selected provider, and play supported single-turn prompts.
      - [x] Play recorded prompts for consecutive turns, roundabouts, arrivals, and supported alerts.
      - [ ] Complete exit-specific recorded prompts and remaining Android maneuver and alert coverage.
    - [ ] Apply downloaded world altitude correction only when the positioning source identifies height above the ellipsoid; this requires a positioning backend that exposes the altitude datum.
- [ ] **Extend widgets and quick actions** — Android [widgets](../OsmAnd/OsmAnd/src/net/osmand/plus/views/mapwidgets/), [quick actions](../OsmAnd/OsmAnd/src/net/osmand/plus/quickaction/actions/); osmlin [WidgetsPage](qml/widgets/WidgetsPage.qml), [Main.qml](qml/Main.qml).
  - [ ] Add missing per-profile widget types and their settings, ordering and visibility controls.
    - [x] Set independent portrait and landscape panel order for device and development widgets and retain it after restart.
    - [ ] Allow placement and panel ordering of widgets currently fixed to their renderer, including navigation, coordinates, markers and solar widgets.
    - [ ] Add intermediate-destination distance and time, map-center altitude, relative and magnetic bearing, and maximum-speed widgets.
    - [ ] Add trip-recording ascent, descent, slope, maximum and average speed, and moving-time widgets.
  - [x] Complete configurable quick-action buttons.
    - [x] Toggle favorites and saved GPX overlays from quick actions.
    - [x] Add remaining map style, orientation and layer actions.
    - [x] Add remaining navigation destination, pause/resume and voice actions.
    - [x] Add the interface action to open the navigation view.
    - [x] Add remaining favorite, marker and track actions.
  - [x] Complete development-plugin FPS and zoom widgets where not yet integrated.

## Travel, Wikipedia and planning

- [x] **Extend travel guides** — Android [wikivoyage](../OsmAnd/OsmAnd/src/net/osmand/plus/wikivoyage/); osmlin [TravelGuide](src/articles/TravelGuide.cpp), [TravelArticlePage](qml/articles/TravelArticlePage.qml).
  - [x] Complete article navigation and linked content.
    - [x] Follow linked articles and GPX routes while retaining article context.
      - [x] Restore the linked travel-reader stack, guide tab and search text after returning from the map.
    - [x] Handle article images and unavailable linked media.
  - [x] Finish saved destinations and regional downloads.
    - [x] Reopen a saved destination's route after restart without the originating book.
    - [x] Offer matching standard-map and Wikipedia downloads for a destination, including multiple or unavailable region matches.
    - [x] Remove a saved article from its list and undo the removal without reopening the book.
- [ ] **Extend route measurement** — Android [measurement tool](../OsmAnd/OsmAnd/src/net/osmand/plus/measurementtool/); osmlin [MeasureRoute](src/routing/MeasureRoute.cpp).
  - [ ] Port remaining Android GPX approximation and snap-to-road controls.
    - [x] Allow progress and cancellation without damaging the original track.
    - [x] Preserve control points and route information when saving the result.
    - [x] Cancel and retry routing without changing the measurement's control points.
    - [x] Preview approximation with a profile and adjustable distance threshold, then apply or cancel it.
    - [ ] Offer Android's approximation warning and straight-line alternative when snapping a timestamped track that needs approximation.

## Favorites, markers, tracks and profiles

- [ ] **Complete linked favorites and markers** — Android [favorites](../OsmAnd/OsmAnd/src/net/osmand/plus/myplaces/favorites/), [map markers](../OsmAnd/OsmAnd/src/net/osmand/plus/mapmarkers/); osmlin [Favorites](src/places/Favorites.cpp), [MapMarkers](src/places/MapMarkers.cpp).
  - [x] Keep linked markers synchronized when favorites or groups are moved, renamed or deleted.
    - [x] Preserve the enabled-group link after a successful rename followed by a failed marker-store write and restart.
    - [x] Distinguish renaming a group from moving its last favorite to a different group.
  - [x] Complete bulk move to marker history with undo and preserved ordering.
    - [x] Restore one linked marker from History without leaving its source waypoint changed if the marker store rejects the write.
    - [x] Recover linked marker history and ordering after interrupted writes across the marker store and source GPX files.
- [ ] **Fill remaining track workflows** — Android [tracks](../OsmAnd/OsmAnd/src/net/osmand/plus/myplaces/tracks/); osmlin [Tracks](src/tracks/Tracks.cpp), [TrackWaypoints](src/tracks/TrackWaypoints.cpp).
  - [ ] Complete Android track appearance options and batch operations not already available.
    - [x] Apply and retain 3D track appearance, render raised walls, and restore the flat line when disabled.
  - [x] Complete per-waypoint appearance and category behavior while preserving GPX extensions.
    - [x] Preserve a waypoint group's visibility after renaming it and reopening the track.
  - [x] Complete smart-folder filter support.
    - [x] Preserve unsupported Android filters when importing and re-exporting a backup.
    - [x] Implement the remaining Android filter types.
  - [ ] Extend editing and analysis for remaining Android segment, split and chart options.
    - [x] Analyze and split an individual segment and select its interval or chart point on the map.
- [x] **Complete profile transfer** — Android [settings](../OsmAnd/OsmAnd/src/net/osmand/plus/settings/); osmlin [ApplicationProfiles](src/settings/ApplicationProfiles.cpp), [ProfileArchive](src/backup/ProfileArchive.cpp).
  - [x] Handle Android profile conflicts without overwriting personal profiles.
  - [x] Preserve unsupported profile preferences for re-export and activate newly supported preferences when appropriate.

## Backup and contributions

- [ ] **Expand local backup categories** — Android [settings backup](../OsmAnd/OsmAnd/src/net/osmand/plus/settings/backend/backup/); osmlin [PlaceBackup](src/backup/PlaceBackup.cpp), [OsfArchive](src/backup/OsfArchive.cpp).
  - [x] Export and restore search history as a selectable Android `.osf` category.
  - [ ] Add remaining Android export and restore categories beyond existing profiles, favorites, tracks and smart folders.
    - [ ] Include applicable settings, map resources, styles, plugins and history.
    - [ ] Preserve unsupported fields where possible and make conflicts recoverable.
  - [ ] Complete category selection and conflict handling for partial restores.
- [ ] **Expand cloud backup** — Android [backup](../OsmAnd/OsmAnd/src/net/osmand/plus/backup/); osmlin [CloudBackup](src/backup/CloudBackup.cpp), [CloudBackupPage](qml/backup/CloudBackupPage.qml).
  - [x] Upload and restore search history through the cloud backup protocol.
  - [x] Restore a selected historical GPX version.
  - [ ] Add remaining data types beyond currently supported GPX and favorite operations.
  - [x] Complete automatic synchronization and per-category settings.
    - [x] Resume GPX and favorites sync after an app restart without re-uploading unchanged data.
    - [x] Retain failed items for retry and recheck remote changes before uploading.
  - [ ] Support remote deletion, trash, historical versions and local/remote conflict resolution.
    - [x] Review local and remote changes by touch before resolving a conflict.
    - [ ] Recover from interrupted deletion using a persistent quarantine.
  - [ ] Handle account entitlement and service limitations through a suitable Linux flow.
- [ ] **Complete OSM contribution workflows** — Android [OSM editing](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/osmedit/); osmlin [OsmNotes](src/editing/OsmNotes.cpp), [OsmPoiEdits](src/editing/OsmPoiEdits.cpp), [OsmGpxUpload](src/editing/OsmGpxUpload.cpp).
  - [ ] Fill remaining Android note, POI and GPX upload actions and offline-draft workflows.
  - [x] Keep failed or conflicting edits available for correction and retry.

## Plugins and hardware

- [ ] **Extend custom plugins** — Android [custom plugins](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/custom/); osmlin [PluginPackages](src/plugins/PluginPackages.cpp).
  - [ ] Support additional package item types, including currently unsupported POI filter and online map source variants.
  - [ ] Complete dynamic download-feed field mappings and retain static entries when a feed fails.
  - [ ] Complete resource cleanup and settings retention on package update, disable and removal.
- [ ] **Complete weather and terrain** — Android [weather](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/weather/); osmlin [WeatherForecast](src/weather/WeatherForecast.cpp), [WeatherForecastDialog](qml/weather/WeatherForecastDialog.qml).
  - [x] Download the named region and its outlying subregions rather than only a map-center area.
  - [x] Add scheduled refresh and Wi-Fi-only options for regional forecasts.
    - [x] Choose manual, twice-daily, daily, or weekly updates for each downloaded region.
    - [x] Refresh queued regions with the forecast screen closed.
    - [x] Resume scheduled regional forecasts at startup when the selected forecast file is missing.
  - [x] Preserve independently downloaded regions and their prior forecasts through failed updates.
- [ ] **Extend external sensors** — Android [external sensors](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/externalsensors/); osmlin [CyclingSensor](src/sensors/CyclingSensor.cpp), [HeartRateSensor](src/sensors/HeartRateSensor.cpp).
  - [ ] Add Bluetooth running speed and cadence.
    - [x] Handle discovery results and retain running-device settings independently of cycling devices.
    - [x] Decode measurements and include compatible fields in GPX recording.
      - [x] Decode running speed and cadence from Bluetooth Running Speed and Cadence measurements.
    - [ ] Verify discovery, connection, and reconnect with a physical Bluetooth Running Speed and Cadence device.
  - [ ] Extend supported ANT+ devices beyond existing heart-rate support where Linux hardware access permits.
  - [ ] Complete remaining sensor and OBD widget/recording fields and reconnection behavior — [Obd2Adapter](src/sensors/Obd2Adapter.cpp).
- [ ] **Complete remaining plugin surfaces** — Android [plugins](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/); osmlin [PluginsPage](qml/plugins/PluginsPage.qml).
  - [ ] Add missing nautical and ski map controls and associated data options.
    - [x] Toggle nautical depth contours from Configure map and open contour settings independently.
  - [ ] Complete imagery sequence navigation, filtering and cache controls — [StreetImageryLayer](src/imagery/StreetImageryLayer.cpp).
    - [x] Follow paginated Mapillary sequences to pictures outside the current map tiles.
    - [x] Find a Panoramax contributor by name and retain the selected account across restarts.
    - [x] Offer Panoramax contributor suggestions as the user types.
    - [x] Provide date pickers for imagery filters.
  - [x] Complete astronomy object search and retain selected object as observation time changes — [Astronomy](src/astronomy/Astronomy.cpp).
  - [ ] Fill remaining photo, audio and video note library actions — [MediaNotes](src/media/MediaNotes.cpp).
    - [x] Collapse and expand groups by media type.
    - [x] Toggle between selecting and deselecting all media notes in selection mode.
    - [x] Browse previous and next media notes from the detail view.
    - [x] Switch between list and grid layouts and retain the choice after reopening.
    - [x] Resize the media grid with a pinch and retain separate column counts for portrait and landscape.
    - [x] Sort the media library and retain the selected sort order after restart.
    - [x] Sort newest or oldest by recording date, with file modification time as a fallback.
    - [x] Sort by distance from the latest location or the map center.
    - [x] Sort audio and video notes by duration, placing files without a known duration last.
    - [x] Show photo, video and audio counts and total library size.
    - [x] Import and list photo and video notes together.
    - [x] Show the recording date, file format, and formatted size in the note viewer.
    - [x] Show video resolution and duration before playback.
    - [x] Show attached favorites in the note viewer and locate them on the map.
    - [x] Detach a note from a favorite after confirmation while keeping the media file.
    - [x] Rename a note and update its favorite attachments.
    - [x] Delete a note and remove its favorite attachments after confirmation.

## Accessibility and Linux integration

- [ ] **Complete accessibility support** — Android [accessibility plugin](../OsmAnd/OsmAnd/src/net/osmand/plus/plugins/accessibility/); osmlin [NavigationInfo](src/routing/NavigationInfo.cpp), [Main.qml](qml/Main.qml).
  - [x] Change and persist speech rate through the accessibility settings.
  - [x] Add remaining accessible navigation controls.
  - [ ] Complete heading alignment feedback for next maneuver and destination.
    - [x] Follow the next maneuver during guidance and the destination otherwise; reset alignment when the target changes.
    - [x] Provide usable feedback when location, compass or speech is unavailable.
    - [ ] Integrate physical vibration on Phosh where supported.
  - [ ] Fill missing screen-reader names, roles, dynamic announcements and keyboard focus behavior across primary flows.
    - [x] Name the search field for screen readers and let keyboard users move between the query and results and open a result.
    - [x] Reach and activate Search further from the keyboard when the result list is empty, with the empty-state explanation available to screen readers.
    - [x] Name offline map actions by region and identify the active transfer and its cancellation control.
    - [x] Identify offline Wikipedia lookups and expose article section headings to screen readers.
    - [x] Expose lane order, recommendations and permitted directions to screen readers during guidance.
    - [x] Distinguish the next and following maneuvers and their distances in the accessibility tree.
    - [x] Expose arrival and saved-navigation prompts as headings, and arrival recalculation failures as alerts.
- [ ] **Complete desktop and Phosh integration** — [main.cpp](src/main.cpp), [desktop entry](osmlin.desktop), [MIME definitions](osmlin-mime.xml).
  - [ ] Complete supported file and URI associations, activation and sharing behavior.
    - [x] Forward geo links, GPX files, and launcher shortcuts to the running desktop window.
    - [x] Import KML and KMZ waypoints and tracks as GPX from the track library or desktop launcher.
    - [x] Forward launcher activation tokens and recover after an interrupted desktop activation.
    - [ ] Verify launcher activation and file associations on physical Phosh.
  - [ ] Handle missing location/compass services and suspend/resume during navigation and recording.
    - [x] Resume requested positioning with a fresh fix after system sleep.
    - [x] Start a new recording segment after sleep and recover the unfinished track.
    - [ ] Verify location and compass service loss and recovery during suspend/resume on a physical Phosh phone.
  - [x] Port background operation controls — Android [notifications](../OsmAnd/OsmAnd/src/net/osmand/plus/notifications/).
    - [x] Expose ongoing operations through Linux and Phosh notifications.
      - [x] Show navigation state and offer pause, resume and stop where supported.
      - [x] Show recording state and offer pause, resume and save without discarding the draft.
      - [x] Show download progress, completion and failure when the window is not foregrounded.
    - [x] Handle window close and backgrounding during navigation, recording and downloads.
      - [x] Keep operations explicitly chosen to continue alive where supported and let the user return to them.
      - [x] Explain when an operation cannot continue and preserve recoverable data.
  - [ ] Port navigation screen-wake controls — Android [TurnScreenOnFragment](../OsmAnd/OsmAnd/src/net/osmand/plus/settings/fragments/TurnScreenOnFragment.java).
    - [x] Set keep-awake versus system timeout per profile.
    - [x] Offer display inhibition on navigation instructions and configurable duration where supported.
    - [ ] Verify waking a sleeping display on Phosh if the platform exposes a supported API.
    - [x] Release inhibition when navigation stops.
    - [x] Release inhibition on exit and continue when inhibition is refused.
    - [ ] Verify the actual compositor inhibition lifecycle on a Phosh device.
  - [ ] Ship remaining translations and support pluralization, RTL layouts and scalable text.
    - [x] Localize offline-map batch results and deletion confirmation with plural forms.
    - [x] Localize primary map and common menu actions in French, German and Arabic.
    - [x] Localize place-sharing actions in French, German and Arabic.
    - [x] Localize street imagery filters and calendar controls in French, German and Arabic.
    - [x] Keep the map menu visible and operable in the Arabic portrait layout.
  - [ ] Provide installable desktop and Phosh packages with required native libraries, resources and Qt/Kirigami dependencies.
    - [x] Build an x86-64 Fedora RPM with native libraries, runtime dependencies, and desktop and MIME integration.
    - [x] Build AMD64 and ARM64 Flatpaks and publish both to the signed development update repository.
    - [ ] Verify the ARM64 Flatpak's map rendering, touch controls, GPS, and compass on physical Phosh.
    - [ ] Verify discovery and installation of a subsequent signed update through GNOME Software on Phosh.
  - [x] Preserve user data when reinstalling or removing the Fedora RPM.
  - [x] Verify user data survives an upgrade between different package versions.
- [ ] **Add missing external controls and dashboard actions** — Android [key commands](../OsmAnd/OsmAnd/src/net/osmand/plus/keyevent/commands/), [dashboard](../OsmAnd/OsmAnd/src/net/osmand/plus/dashboard/); osmlin [DashboardPage](qml/widgets/DashboardPage.qml).
  - [x] Support configurable keyboard or external-controller actions for map movement, search, recentering and navigation.
  - [x] Complete dashboard card configuration and links to their owning screens.
    - [x] Show the destination and intermediate stops, and link to the map and route editor.
    - [x] Reorder and remove route waypoints from dashboard rows with confirmation.
    - [x] Show featured plugins with enabled state and link to the Plugins screen.
    - [x] Offer the first-use choice between the dashboard and the main menu.
    - [x] Surface a previous-run crash with a local diagnostic action.
  - [ ] Choose Linux equivalents for vehicle-display integration and Android-only purchase/entitlement flows where those features are in scope.
