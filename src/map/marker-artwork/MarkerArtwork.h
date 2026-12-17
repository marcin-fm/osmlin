#pragma once

#include <OsmAndCore/SkiaUtilities.h>
#include <OsmAndCore/SingleSkImage.h>
#include <QColor>
#include <QImage>
#include <QString>

namespace MarkerArtwork {
OsmAnd::SingleSkImage symbolImage(const QImage &image);
OsmAnd::SingleSkImage transitStopIcon(qreal scale, bool night, quint32 color, bool endpoint);
OsmAnd::SingleSkImage placePin(qreal scale, const QColor &color);
OsmAnd::SingleSkImage aisPin(qreal scale);
sk_sp<const SkImage> favoritePin(qreal scale, const QColor &color, const QString &shape, const QString &icon);
OsmAnd::SingleSkImage notePin(qreal scale, bool closed, bool draft);
OsmAnd::SingleSkImage locationDot(qreal scale);
}
