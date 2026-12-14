#pragma once

#include "tracks/Tracks.h"
#include <cmath>

namespace Track3DPolicy {

inline QList<float> heights(const Tracks::Segment &track, qsizetype count)
{
    QList<float> result;
    const auto values = track.visualization == QStringLiteral("speed") ? track.speeds
        : track.visualization == QStringLiteral("altitude") ? track.elevations
        : track.sensorValues.value(track.visualization);
    for (qsizetype i = 0; i < count; ++i) {
        double height = track.visualization == QStringLiteral("fixed_height") ? track.fixedHeight
            : i < values.size() && std::isfinite(values.at(i)) ? values.at(i) : 0;
        if (track.visualization == QStringLiteral("speed"))
            height *= 10;
        result.append(float(height));
    }
    return result;
}

enum class WallMapping { None, Wall, Line };

inline WallMapping wallMapping(const Tracks::Segment &track, qsizetype lineColorCount, qsizetype pointCount)
{
    if (track.wallColors.size() == pointCount)
        return WallMapping::Wall;
    if ((track.wallColor == QStringLiteral("upward_gradient") || track.wallColor == QStringLiteral("downward_gradient"))
        && lineColorCount == pointCount)
        return WallMapping::Line;
    return WallMapping::None;
}

inline float nearAlpha(const QString &wall, float alpha)
{
    return wall == QStringLiteral("none") || wall == QStringLiteral("upward_gradient") ? 0 : alpha;
}

inline float farAlpha(const QString &wall, float alpha)
{
    return wall == QStringLiteral("none") || wall == QStringLiteral("downward_gradient") ? 0 : alpha;
}

inline bool showElevated(const QString &position) { return position != QStringLiteral("bottom"); }
inline bool showSurface(const QString &position) { return position != QStringLiteral("top"); }

}
