# osmlin

**Offline maps and navigation for Linux desktops and phones.**

osmlin brings [OsmAnd](https://osmand.net/)'s mapping and navigation to Linux,
with an interface built using Qt and Kirigami. Take your maps with you, find
places, plan a route, and explore even when you're offline.

## Explore

- **Offline maps:** download regions, search addresses and points of interest,
  and browse travel guides without a network connection.
- **Navigation:** plan driving, cycling, walking, and public transport routes,
  with turn-by-turn guidance and optional voice prompts.
- **Tracks and places:** record and explore GPX tracks, save favorites and
  markers, and import or export your data.
- **Make the map yours:** switch map styles, display terrain and raster layers,
  and customize profiles and widgets.
- **More when connected:** explore street imagery, download weather forecasts,
  and contribute OpenStreetMap notes.

osmlin is in development. Features and device support are still evolving; the
[guide](docs/guide.md) describes setup, capabilities, and current limitations.

## Get osmlin

Open the Flatpak installer:

[Install osmlin](https://marcin-fm.github.io/osmlin/osmlin.flatpakref)

Or run:

```sh
flatpak install https://marcin-fm.github.io/osmlin/osmlin.flatpakref
```

See the [Flatpak guide](packaging/flatpak/README.md) or
[build from source](docs/guide.md#build-and-run).

## Documentation

See the [user and developer guide](docs/guide.md) for using features, building,
packaging, and running tests. Known missing functionality is tracked in
[MISSING_FUNCTIONALITY.md](MISSING_FUNCTIONALITY.md).

Contributors can start with the [contributing guide](docs/contributing.md).

## Issues and ideas

Found a bug, have a suggestion, or just want to share a half-formed idea? Please
[open an issue](https://github.com/marcin-fm/osmlin/issues) — informal posts,
wild ideas, and shitposts are welcome too. Issues are handled by an AI agent,
with a human helping when needed.

## License and attribution

osmlin's own code is licensed under the [GNU General Public License, version 3
or later](LICENSE) (GPL-3.0-or-later). It builds on OsmAnd and its native core;
see [OsmAnd's license and attribution](https://github.com/osmandapp/OsmAnd/blob/master/LICENSE)
and [authors](https://github.com/osmandapp/OsmAnd/blob/master/AUTHORS.md).

Third-party code, artwork, map data, and other resources have their own terms.
In particular, OsmAnd's upstream license identifies its UI/UX artwork as
[CC BY-NC-ND 4.0](https://creativecommons.org/licenses/by-nc-nd/4.0/) and
notes that some artwork is proprietary. The GPL grant for osmlin code does not
override those terms; check the applicable upstream notices for the resources
you use or redistribute.
