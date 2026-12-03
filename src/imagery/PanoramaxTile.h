#pragma once

#include "StreetImageryTile.h"

#include <QByteArray>

namespace Panoramax {

using StreetImagery::MaxTileBytes;
using StreetImagery::Picture;
using StreetImagery::Tile;

inline constexpr int SequenceZoom = 15;
inline constexpr int PictureZoom = 17;
std::optional<Tile> decodeTile(const QByteArray &bytes, int zoom, int x, int y);

}
