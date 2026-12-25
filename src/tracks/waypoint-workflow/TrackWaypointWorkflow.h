#pragma once

#include <QtGlobal>
#include <QPointF>
#include <QString>
#include <QVariantMap>

class Tracks;

// Owns the GPX waypoint edit, persistence, refresh, and publication workflow.
class TrackWaypointWorkflow
{
public:
    explicit TrackWaypointWorkflow(Tracks &tracks) : m_tracks(tracks) {}

    bool setVisitedAt(int row, int waypoint, qint64 visitedAt);
    bool add(const QString &fileName, const QPointF &location, const QString &name,
             const QString &category, const QString &description, const QVariantMap &appearance);
    bool update(const QString &fileName, const QVariantMap &original, const QString &name,
                const QString &category, const QString &description, const QVariantMap &appearance);
    bool remove(const QString &fileName, const QVariantMap &original);
    bool setGroupVisible(const QString &fileName, const QString &group, bool visible);
    bool updateGroup(const QString &fileName, const QString &group, const QVariantMap &changes);

private:
    bool edit(const QString &fileName, const QVariantMap &original, const QVariantMap &replacement);
    Tracks &m_tracks;
};
