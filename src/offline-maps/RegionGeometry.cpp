#include <OsmAndCore/QtExtensions.h>

#include "MapRegionBrowser.h"

#include <QPolygon>
#include <QSet>

#include <OsmAndCore/Utilities.h>

#include <limits>
#include <optional>

namespace {
std::optional<QPoint> regionPosition(const QPointF &location)
{
    if (!qIsFinite(location.x()) || !qIsFinite(location.y()) || qAbs(location.x()) > 180
        || qAbs(location.y()) > 85.05112878)
        return std::nullopt;
    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    return QPoint(point.x, point.y);
}
}

QSet<QString> MapRegionBrowser::downloadNamesAt(const QPointF &location) const
{
    const auto position = regionPosition(location);
    if (!position)
        return {};
    QSet<QString> names;
    for (const auto &region : regions) {
        for (const auto &boundary : region.boundaries) {
            if (!QPolygon(boundary).containsPoint(*position, Qt::OddEvenFill))
                continue;
            auto id = region.id;
            QSet<QString> visited;
            while (!id.isEmpty() && !visited.contains(id)) {
                visited.insert(id);
                const auto *match = regionById(id);
                if (!match)
                    break;
                if (!match->downloadName.isEmpty())
                    names.insert(match->downloadName.toCaseFolded());
                id = match->parent;
            }
            break;
        }
    }
    return names;
}

QVariantMap MapRegionBrowser::weatherRegionAt(const QPointF &location) const
{
    const auto position = regionPosition(location);
    if (!position)
        return {};

    const Region *selected = nullptr;
    qint64 smallest = std::numeric_limits<qint64>::max();
    for (const auto &region : regions) {
        for (const auto &boundary : region.boundaries) {
            const QPolygon polygon(boundary);
            const auto rectangle = polygon.boundingRect();
            const auto area = qint64(rectangle.width()) * rectangle.height();
            if (area < smallest && polygon.containsPoint(*position, Qt::OddEvenFill)) {
                selected = &region;
                smallest = area;
            }
        }
    }
    if (!selected)
        return {};

    const auto regionRect = [](const Region &region) {
        QRect rect;
        for (const auto &boundary : region.boundaries) {
            const auto part = QPolygon(boundary).boundingRect();
            if (!part.isEmpty())
                rect = rect.isEmpty() ? part : rect.united(part);
        }
        return rect;
    };
    const auto parentRect = regionRect(*selected);
    QList<QRect> rectangles;
    if (!parentRect.isEmpty())
        rectangles.append(parentRect);
    for (const auto &region : regions) {
        if (region.id == selected->id)
            continue;
        auto parent = region.parent;
        QSet<QString> visited;
        while (!parent.isEmpty() && parent != selected->id && !visited.contains(parent)) {
            visited.insert(parent);
            const auto *ancestor = regionById(parent);
            parent = ancestor ? ancestor->parent : QString();
        }
        if (parent != selected->id)
            continue;
        const auto childRect = regionRect(region);
        if (!childRect.isEmpty() && (parentRect.isEmpty() || !parentRect.contains(childRect)))
            rectangles.append(childRect);
    }
    QVariantList bounds;
    for (const auto &rect : rectangles) {
        const auto topLeft = OsmAnd::Utilities::convert31ToLatLon({rect.left(), rect.top()});
        const auto bottomRight = OsmAnd::Utilities::convert31ToLatLon({rect.right(), rect.bottom()});
        bounds.append(QRectF(QPointF(topLeft.longitude, bottomRight.latitude),
                             QPointF(bottomRight.longitude, topLeft.latitude)));
    }
    return {{QStringLiteral("id"), selected->id},
            {QStringLiteral("title"), selected->title},
            {QStringLiteral("bounds"), bounds}};
}
