#pragma once

#include "RecordingMetrics.h"
#include "tracks/recording/RecordingSplit.h"

#include <QDate>
#include <QDateTime>
#include <QMap>
#include <QPointF>
#include <QString>
#include <memory>

namespace OsmAnd { class GpxDocument; }

// Converts a validated recording into dated GPX documents without publishing them.
class RecordingAssembly
{
public:
    struct Waypoint {
        qint64 id;
        QPointF location;
        QDateTime time;
        QString name;
        QString category;
        QString description;
        QString color;
        QString icon;
        QString background;
        QString address;
    };
    struct Result {
        QMap<QDate, std::shared_ptr<OsmAnd::GpxDocument>> documents;
        QMap<QDate, QList<QPair<QString, QString>>> rawLinks;
    };
    static Result assemble(const QList<RecordingSplitEvent> &events,
                           const QList<const RecordingMetrics::RecordedFix *> &fixes,
                           const QList<Waypoint> &waypoints, bool autoSplit,
                           const QString &trackName, const QString &activity);
};
