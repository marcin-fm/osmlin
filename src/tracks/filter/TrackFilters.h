#pragma once

#include <QDate>
#include <QString>
#include <QVariantMap>
#include <optional>

namespace TrackFilters {

struct Track {
    QString fileName;
    QString name;
    QDate date;
    double distance = 0;
    double duration = 0;
    double maximumAltitude = -100;
    bool visible = false;
    bool hasWaypoints = false;
    QVariantMap metrics;
    QString activity;
    QString city;
    QString color;
    QString width;
    bool hasVehicleMetrics = false;
    bool cityKnown = true;
    bool hasMaximumAltitude = true;
    qint64 creationTime = 0;
    bool hasCreationTime = false;
};

// Criteria are stored in metres, seconds, and ISO calendar dates.
std::optional<QVariantMap> normalize(const QVariantMap &criteria);
bool matches(const QVariantMap &criteria, const Track &track);

}
