#pragma once

#include <QByteArray>

namespace PlaceBackupFixtures {
inline const auto androidBackupManifest = QByteArrayLiteral(R"({"version":3,"items":[
    {"type":"FAVOURITES","file":"favorites-Walks.gpx"},
    {"type":"GPX","file":"/tracks/Trips.osf/River.gpx","subtype":"gpx","color":"#80665544","width":"12"},
    {"type":"GLOBAL","file":"general_settings.json"}
]})");

inline const auto androidFavoriteGpx = QByteArrayLiteral(
    "<gpx version=\"1.1\"><wpt lat=\"56.93\" lon=\"24.15\">"
    "<name>Bridge</name><type>Walks</type></wpt></gpx>");
}
