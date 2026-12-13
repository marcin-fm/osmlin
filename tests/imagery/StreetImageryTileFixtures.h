#pragma once

#include <QByteArray>
#include <proto/vector_tile.pb.h>

using OsmAnd::VectorTile::Tile_Feature;
using OsmAnd::VectorTile::Tile_Layer;

void addProperty(Tile_Layer *layer, Tile_Feature *feature, const char *name, const char *text);
QByteArray sampleTile(const char *timestamp = "2024-07-18 07:48:24.248987+02",
                      const char *sequenceDate = "2024-07-18", const char *sequenceTimestamp = nullptr,
                      const char *sequenceType = nullptr, bool omitPictureDate = false);
QByteArray sampleMapillaryTile(bool withNeighbors = false, const char *sequence = "river");
