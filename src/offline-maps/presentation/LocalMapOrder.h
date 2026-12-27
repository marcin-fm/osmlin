#pragma once

#include "offline-maps/MapCatalog.h"

namespace LocalMapOrder {

enum class Sort { Name, LargestFirst, NameDescending };
enum class Group {
    Unknown = -1,
    Standard,
    Roads,
    Terrain,
    Nautical,
    Travel,
    Stars,
    Fonts,
    Online,
    Tracks,
    Weather,
    Voices
};

inline Group groupFor(MapCatalog::Type type)
{
    switch (type) {
    case MapCatalog::Type::Standard: return Group::Standard;
    case MapCatalog::Type::Roads: return Group::Roads;
    case MapCatalog::Type::Contours:
    case MapCatalog::Type::Hillshade:
    case MapCatalog::Type::Slope:
    case MapCatalog::Type::GeoTiff: return Group::Terrain;
    case MapCatalog::Type::Depth:
    case MapCatalog::Type::DepthContour: return Group::Nautical;
    case MapCatalog::Type::Wikipedia:
    case MapCatalog::Type::Travel: return Group::Travel;
    case MapCatalog::Type::StarMap: return Group::Stars;
    case MapCatalog::Type::Font: return Group::Fonts;
    case MapCatalog::Type::Sqlite: return Group::Online;
    case MapCatalog::Type::Gpx: return Group::Tracks;
    case MapCatalog::Type::Weather: return Group::Weather;
    case MapCatalog::Type::Voice: return Group::Voices;
    }
    return Group::Unknown;
}

inline bool precedes(bool leftBackedUp, MapCatalog::Type leftType, qint64 leftSize, const QString &leftTitle,
                     bool rightBackedUp, MapCatalog::Type rightType, qint64 rightSize, const QString &rightTitle,
                     Sort sort)
{
    if (leftBackedUp != rightBackedUp)
        return !leftBackedUp;

    auto leftGroup = groupFor(leftType);
    auto rightGroup = groupFor(rightType);
    if (leftGroup == Group::Unknown)
        leftGroup = Group::Stars;
    if (rightGroup == Group::Unknown)
        rightGroup = Group::Stars;
    if (leftGroup != rightGroup)
        return leftGroup < rightGroup;

    if (sort == Sort::LargestFirst && leftSize != rightSize)
        return leftSize > rightSize;
    const auto comparison = leftTitle.compare(rightTitle, Qt::CaseInsensitive);
    return sort == Sort::NameDescending ? comparison > 0 : comparison < 0;
}

}
