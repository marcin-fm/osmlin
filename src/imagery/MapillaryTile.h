#pragma once

#include "StreetImageryTile.h"

#include <QByteArray>

namespace Mapillary {

inline constexpr int SequenceZoom = 13;
inline constexpr int ImageZoom = 14;
inline constexpr int ImageDisplayZoom = 17;

struct Filters
{
    QDate from;
    QDate through;
    bool panoramaOnly = false;

    bool accepts(const StreetImagery::Picture &picture) const;
};

std::optional<StreetImagery::Tile> decodeTile(const QByteArray &bytes, int zoom, int x, int y);

}
