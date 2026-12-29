#include "MarkerArtwork.h"

#include <QBuffer>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <algorithm>
#include <OsmAndCore.h>
#include <OsmAndCore/ICoreResourcesProvider.h>

namespace MarkerArtwork {
namespace {
template<typename Draw>
void paintMarker(QImage &image, qreal scale, Draw draw)
{
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    draw(painter);
    painter.end();
}
}

OsmAnd::SingleSkImage symbolImage(const QImage &image)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return OsmAnd::SingleSkImage(OsmAnd::SkiaUtilities::createImageFromData(buffer.data()));
}

OsmAnd::SingleSkImage transitStopIcon(qreal scale, bool night, quint32 color, bool endpoint)
{
    const int size = endpoint ? 14 : 9;
    QImage image(qRound(size * scale), qRound(size * scale), QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        auto routeColor = QColor::fromRgba(color);
        routeColor.setAlpha(255);
        painter.setPen(QPen(night ? Qt::black : Qt::white, 2));
        painter.setBrush(routeColor);
        painter.drawEllipse(QRectF(1, 1, size - 2, size - 2));
        if (endpoint) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(qGray(routeColor.rgb()) < 128 ? Qt::white : Qt::black);
            painter.drawEllipse(QPointF(size / 2.0, size / 2.0), 2, 2);
        }
    });
    return symbolImage(image);
}

OsmAnd::SingleSkImage placePin(qreal scale, const QColor &color)
{
    QImage image(qRound(32 * scale), qRound(40 * scale), QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        QPainterPath outline;
        outline.moveTo(16, PlacePinTipY);
        outline.cubicTo(12, 31, 2, 24, 2, 16);
        outline.cubicTo(2, 8, 8, 2, 16, 2);
        outline.cubicTo(24, 2, 30, 8, 30, 16);
        outline.cubicTo(30, 24, 20, 31, 16, PlacePinTipY);
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(color);
        painter.drawPath(outline);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(QPointF(16, PlacePinHeadY), 5, 5);
    });

    return symbolImage(image);
}

OsmAnd::SingleSkImage aisPin(qreal scale)
{
    const int size = std::max(1, qRound(32 * scale));
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        painter.setPen(QPen(Qt::darkGray, 2));
        painter.setBrush(QColor(QStringLiteral("#42b85a")));
        painter.drawPolygon(QPolygonF{{16, 2}, {27, 27}, {16, 23}, {5, 27}});
    });
    return symbolImage(image);
}

sk_sp<const SkImage> favoritePin(qreal scale, const QColor &color, const QString &shape, const QString &icon)
{
    const int size = std::max(1, qRound(30 * scale));
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(color);
        const QRectF bounds(2, 2, 26, 26);
        if (shape == QStringLiteral("square"))
            painter.drawRoundedRect(bounds, 4, 4);
        else if (shape == QStringLiteral("octagon"))
            painter.drawPolygon(QPolygonF{{9, 2}, {21, 2}, {28, 9}, {28, 21},
                                           {21, 28}, {9, 28}, {2, 21}, {2, 9}});
        else if (shape == QStringLiteral("comment")) {
            QPainterPath outline;
            outline.moveTo(6, 2);
            outline.lineTo(24, 2);
            outline.quadTo(28, 2, 28, 6);
            outline.lineTo(28, 22);
            outline.quadTo(28, 26, 24, 26);
            outline.lineTo(11, 26);
            outline.lineTo(4, 29);
            outline.lineTo(4, 25);
            outline.quadTo(2, 24, 2, 22);
            outline.lineTo(2, 6);
            outline.quadTo(2, 2, 6, 2);
            outline.closeSubpath();
            painter.drawPath(outline);
        } else {
            painter.drawEllipse(bounds);
        }
    });

    const auto base = symbolImage(image);
    const auto resource = OsmAnd::getCoreResourcesProvider();
    auto glyph = icon.isEmpty() ? QByteArray()
        : resource->getResource(QStringLiteral("map/icons/%1.svg").arg(icon));
    if (glyph.isEmpty())
        glyph = resource->getResource(QStringLiteral("map/icons/special_star.svg"));
    if (glyph.isEmpty() || !base.sp)
        return base.sp;
    const auto symbol = OsmAnd::SkiaUtilities::createImageFromVectorData(glyph, 15 * scale, 15 * scale);
    if (symbol) {
        if (const auto merged = OsmAnd::SkiaUtilities::mergeImages({base.sp, symbol}))
            return merged;
    }
    return base.sp;
}

OsmAnd::SingleSkImage notePin(qreal scale, bool closed, bool draft)
{
    const int size = qRound(24 * scale);
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(draft ? QColor("#e09620") : closed ? QColor("#268050") : QColor("#bd342a"));
        painter.drawEllipse(QRectF(1.5, 1.5, 21, 21));
        painter.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap));
        if (draft) {
            painter.drawLine(7, 12, 17, 12);
            painter.drawLine(12, 7, 12, 17);
        } else if (closed) {
            painter.drawLine(7, 12, 10, 15);
            painter.drawLine(10, 15, 17, 8);
        } else {
            painter.drawLine(12, 7, 12, 12);
            painter.drawPoint(12, 16);
        }
    });
    return symbolImage(image);
}

OsmAnd::SingleSkImage locationDot(qreal scale)
{
    QImage image(qRound(24 * scale), qRound(24 * scale), QImage::Format_ARGB32_Premultiplied);
    paintMarker(image, scale, [&](QPainter &painter) {
        painter.setPen(QPen(Qt::white, 3));
        painter.setBrush(QColor(QStringLiteral("#2678e5")));
        painter.drawEllipse(QPointF(12, 12), 9, 9);
    });
    return symbolImage(image);
}

}
