#pragma once

#include "StopEditTransaction.h"

namespace RouteQuickAction { struct Decision; enum class StartSource; enum class Removal; }
class QGeoPositionInfo;
class TrackApproachState;
class RouteProgressSession;

// Committed itinerary. The planner owns publication, guidance and the
// progress cursor; a draft is a separate, uncommitted transaction.
class RouteTargets
{
public:
    static std::optional<RouteTargets> through(const QList<QPointF> &points);

    const QPointF &start() const { return m_start; }
    const QPointF &end() const { return m_end; }
    bool destinationSet() const { return m_destinationSet; }
    const QList<QPointF> &allStops() const { return m_stops; }
    QList<QPointF> itinerary(QList<QPointF> remaining) const;
    QGeoCoordinate nextExplicitTarget(qsizetype passed) const;
    StopEditTransaction::Snapshot snapshot(const QString &profile, bool hasStart) const;

    void chooseStart(QPointF point) { m_start = point; }
    void chooseEnd(QPointF point);
    void appendWaypoint(QPointF point) { m_stops.append(point); }
    void clearItinerary();
    void retainStops(QList<QPointF> remaining);
    bool restoreDeparture(QPointF start, QList<QPointF> stops);
    void applyQuickAction(const RouteQuickAction::Decision &decision, QPointF point, int action,
                          QPointF trackEnd, const QList<QPointF> &remainingStops);
    void retargetStart(RouteQuickAction::StartSource source, QPointF point,
                       const QGeoPositionInfo &fix, TrackApproachState *track);
    RouteQuickAction::Removal removeNext(bool ready, bool hasDestination, bool guiding, bool paused,
                                         bool validFix, bool busy, qsizetype passed);
    bool resumeAfterRemoval(bool guiding, bool paused, RouteProgressSession &progress,
                            TrackApproachState *track);
    void commitDraft(const StopEditTransaction::Delta &delta);
    bool reverseItinerary();

    bool insertWaypoint(const QPointF &point, int position, bool hasStart);
    void setStopName(const QPointF &point, const QString &name);
    bool moveWaypoint(qsizetype from, qsizetype to);
    bool removeWaypoint(qsizetype index);
    bool orderWaypoints(const QGeoCoordinate &origin);
    bool moveTarget(qsizetype index, int direction);
    enum class Removal { Rejected, Changed, ClearRoute };
    Removal removeTarget(qsizetype index, const QPointF &expected);

private:
    friend class MapViewTest;
    friend class TrackTargetTest;
    QPointF m_start, m_end;
    QList<QPointF> m_stops;
    QList<QPair<QPointF, QString>> m_stopNames;
    bool m_destinationSet = false;
};
