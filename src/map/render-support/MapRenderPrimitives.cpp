#include <OsmAndCore/QtExtensions.h>
#include "MapRenderPrimitives.h"
#include "map/Track3DPolicy.h"
#include "map/marker-artwork/MarkerArtwork.h"

#include <QPainter>
#include <OsmAndCore/Map/VectorLineBuilder.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>

void MapRenderPrimitives::addLine(qreal scale, const std::shared_ptr<OsmAnd::VectorLinesCollection> &collection,
                                 const QList<QPointF> &path, quint32 fill, quint32 outline, double width, int order,
                                 bool dashed, const QList<quint32> &colors, bool arrows,
                                 const Tracks::Segment *track, bool solidColors)
{
    OsmAnd::VectorLineBuilder builder;
    const auto lineScale = 2 * scale;
    QList<OsmAnd::PointI> points;
    points.reserve(path.size());
    for (const auto &location : path)
        points.append(OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()}));
    // Android's GeometryWayDrawer scales its stroke by two for the core renderer.
    builder
        .setPoints(points)
        .setLineId(order)
        .setBaseOrder(order)
        .setLineWidth(width * lineScale)
        .setOutlineWidth(outline ? lineScale : 0)
        .setFillColor(OsmAnd::FColorARGB(fill))
        .setOutlineColor(OsmAnd::FColorARGB(outline));
    if (dashed || (track && track->lineStyle == QStringLiteral("dashed")))
        builder.setLineDash({4 * lineScale, 4 * lineScale});
    else if (track && track->lineStyle == QStringLiteral("dotted"))
        builder.setLineDash({lineScale, 3 * lineScale});
    if (arrows) {
        const int size = qMax(1, qRound(16 * scale));
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Qt::white, qMax(1.0, 2.0 * scale), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF{QPointF(size * .25, size * .7), QPointF(size * .5, size * .35),
                                       QPointF(size * .75, size * .7)});
        painter.end();
        builder.setPathIcon(MarkerArtwork::symbolImage(image)).setPathIconStep(48 * scale).setShouldShowArrows(true);
    }
    QList<OsmAnd::FColorARGB> lineMapping;
    if (colors.size() == points.size()) {
        for (const auto color : colors)
            lineMapping.append(OsmAnd::FColorARGB(color));
        builder.setColorizationMapping(lineMapping).setColorizationScheme(solidColors ? 2 : 1);
    }
    if (track && !track->visualization.isEmpty()) {
        const auto heights = Track3DPolicy::heights(*track, points.size());
        const QColor color = QColor::fromRgba(fill);
        const float alpha = color.alphaF();
        const auto wall = track->wallColor;
        const auto wallMapping = Track3DPolicy::wallMapping(*track, colors.size(), points.size());
        if (wallMapping == Track3DPolicy::WallMapping::Wall) {
            QList<OsmAnd::FColorARGB> mapping;
            for (const auto color : track->wallColors)
                mapping.append(OsmAnd::FColorARGB(color));
            builder.setOutlineColorizationMapping(mapping).setColorizationScheme(solidColors ? 2 : 1);
        } else if (wallMapping == Track3DPolicy::WallMapping::Line) {
            builder.setOutlineColorizationMapping(lineMapping);
        }
        const float nearAlpha = Track3DPolicy::nearAlpha(wall, alpha);
        const float farAlpha = Track3DPolicy::farAlpha(wall, alpha);
        const bool mappedWall = wallMapping != Track3DPolicy::WallMapping::None;
        builder.setHeights(heights)
            .setElevationScaleFactor(track->exaggeration)
            .setElevatedLineVisibility(Track3DPolicy::showElevated(track->linePosition))
            .setSurfaceLineVisibility(Track3DPolicy::showSurface(track->linePosition))
            .setOutlineWidth(width * lineScale / 2)
            .setNearOutlineColor(OsmAnd::FColorARGB(nearAlpha, mappedWall ? 1 : color.redF(), mappedWall ? 1 : color.greenF(), mappedWall ? 1 : color.blueF()))
            .setFarOutlineColor(OsmAnd::FColorARGB(farAlpha, mappedWall ? 1 : color.redF(), mappedWall ? 1 : color.greenF(), mappedWall ? 1 : color.blueF()));
    }
    builder.buildAndAddToCollection(collection);
}
