#pragma once

#include <QList>
#include <QPointF>
#include <QVariantMap>

namespace TrackIntervals {
struct Sample {
    QPointF location;
    double distance;
    double elapsed;
    double elevation;
    double speed;
    qint64 edgeSeconds = 0;
    qint64 timestamp = 0;
    qint64 chartMillis = 0;
};

QVariantMap intervals(const QList<QList<Sample>> &sections, double interval, bool byDistance);
QVariantMap slopeIntervals(const QList<QList<Sample>> &sections);
}
