#pragma once

#include "RecordingAssembly.h"
#include "RecordingMetrics.h"
#include "tracks/recording/RecordingSplit.h"

#include <QLockFile>
#include <QSqlDatabase>

// Owns the persistent recording buffer and its exclusive database connection.
class RecordingDraftStore
{
public:
    using Waypoint = RecordingAssembly::Waypoint;
    struct Snapshot {
        RecordingMetrics metrics;
        QList<Waypoint> waypoints;
        QString trackName;
        QString fileStem;
        bool segmentPending = false;
    };
    explicit RecordingDraftStore(const QString &path);
    ~RecordingDraftStore();
    void open(const QString &path);
    bool isOpen() const { return m_database.isOpen(); }
    QString error() const { return m_error; }
    bool restore(Snapshot &snapshot);
    bool insertWaypoint(Waypoint &point, const QString &trackName, const QString &stem);
    bool updateWaypoint(const Waypoint &point);
    bool removeWaypoint(qint64 id);
    bool insertFix(const RecordingMetrics::RecordedFix &fix, int segment, const QString &name, const QString &stem);
    bool startSegment(qint64 afterFix);
    bool boundaries(const RecordingMetrics &metrics, QList<RecordingSplitEvent> &events,
                    QList<const RecordingMetrics::RecordedFix *> &fixes);
    bool clear();
private:
    QLockFile m_lock;
    QSqlDatabase m_database;
    QString m_error;
};
