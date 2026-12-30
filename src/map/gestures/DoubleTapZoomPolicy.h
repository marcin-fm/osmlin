#pragma once

#include <QPointF>
#include <QtGlobal>
#include <cmath>

// OsmAnd's detector compares independently truncated physical coordinates.
namespace DoubleTapZoomPolicy {

inline qint64 distanceSquared(const QPointF &a, const QPointF &b)
{
    const qint64 x = qint64(a.x()) - qint64(b.x());
    const qint64 y = qint64(a.y()) - qint64(b.y());
    return x * x + y * y;
}

inline bool secondDown(const QPointF &first, const QPointF &second, int slop,
                       qint64 firstUpTime, qint64 secondDownTime)
{
    return secondDownTime >= firstUpTime && secondDownTime - firstUpTime <= 300
        && distanceSquared(first, second) < qint64(slop) * slop;
}

inline bool startsDrag(const QPointF &second, const QPointF &current, int slop)
{
    return distanceSquared(second, current) > qint64(slop) * slop;
}

inline bool completesTap(const QPointF &second, const QPointF &up, int slop,
                         qint64 downTime, qint64 upTime, int longPressTimeout)
{
    return upTime >= downTime && upTime - downTime < longPressTimeout
        && distanceSquared(second, up) < qint64(slop) * slop;
}

// Logical density avoids reliance on missing or fabricated physical screen
// dimensions, at the cost of differing from Android's physical xdpi.
inline qreal logicalPhysicalDpi(qreal logicalDpi, qreal screenDpr)
{
    const qreal logical = logicalDpi * screenDpr;
    return std::isfinite(logical) && logical > 0 ? logical : 160;
}

inline qreal dragZoom(const QPointF &firstDown, const QPointF &current,
                      qreal xdpi, int displayHeightPx)
{
    if (xdpi <= 0 || displayHeightPx < 4)
        return 0;
    const int pixels = int(firstDown.y() - current.y());
    const auto dp = std::floor(pixels / (xdpi / 160.0) + 0.5);
    return -4 * dp / (displayHeightPx / 4);
}
}
