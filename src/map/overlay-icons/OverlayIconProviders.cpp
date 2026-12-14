#include <OsmAndCore/QtExtensions.h>

#include "OverlayIconProviders.h"

#include <QBuffer>
#include <QPainter>

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/SkiaUtilities.h>

PoiIcons::PoiIcons(qreal scale, bool labels)
    : CoreResourcesAmenityIconProvider(OsmAnd::getCoreResourcesProvider(), scale), m_labels(labels)
{
    QImage image(qRound(18 * scale), qRound(18 * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(Qt::white, 2));
    painter.setBrush(QColor(QStringLiteral("#9d4f16")));
    painter.drawEllipse(QPointF(9, 9), 7, 7);
    painter.end();
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    m_fallback = OsmAnd::SkiaUtilities::createImageFromData(buffer.data());
}

sk_sp<SkImage> PoiIcons::getIcon(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                                 OsmAnd::ZoomLevel zoom, bool large)
{
    auto icon = CoreResourcesAmenityIconProvider::getIcon(poi, zoom, large);
    return icon ? icon : m_fallback;
}

QString PoiIcons::getCaption(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                             OsmAnd::ZoomLevel zoom) const
{
    return m_labels && poi ? poi->getName(QString(), false) : QString();
}

TransportStopIcons::TransportStopIcons(qreal scale, bool night)
{
    QImage image(qRound(16 * scale), qRound(16 * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(night ? Qt::black : Qt::white, 1));
    painter.setBrush(night ? QColor(69, 130, 186) : QColor(32, 90, 150));
    painter.drawRoundedRect(QRectF(1, 1, 14, 14), 3, 3);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawRoundedRect(QRectF(4, 4, 8, 7), 1, 1);
    painter.drawEllipse(QRectF(4, 11, 2, 2));
    painter.drawEllipse(QRectF(10, 11, 2, 2));
    painter.end();
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    m_icon = OsmAnd::SkiaUtilities::createImageFromData(buffer.data());
}

sk_sp<const SkImage> TransportStopIcons::getIcon(const std::shared_ptr<const OsmAnd::TransportRoute> &,
                                                 OsmAnd::ZoomLevel, bool) const
{
    return m_icon;
}
