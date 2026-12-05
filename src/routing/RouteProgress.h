#pragma once

#include "RouteProvider.h"

#include <QDateTime>
#include <QGeoPositionInfo>

// Position matching from RoutingHelper.calculateCurrentRoute.
class RouteProgress
{
public:
    struct Update {
        QString instruction;
        double remaining = 0;
        double nextTurn = 0;
        bool offRoute = false;
        bool arrived = false;
        qsizetype passedStops = 0;
        qsizetype spokenStep = -1;
        double spokenDistance = 0;
        double remainingSeconds = 0;
        qsizetype followingStep = -1;
        double followingDistance = 0;
        qsizetype immediateStep = -1;
        qsizetype matchedEdge = -1;
        double remainingToStop = 0;
        double secondsToStop = 0;
        bool wrongDirection = false;
        double distanceFromRoute = 0;
        bool turnAround = false;
        qsizetype currentNode = 0;
        qsizetype guidanceStep = -1;
        double guidanceDistance = 0;
        qsizetype guidanceFollowingStep = -1;
        double guidanceFollowingDistance = 0;
        bool guidanceIntermediate = false;
    };

    void reset(const RouteProvider::Route &route, const QList<QPointF> &stops = {});
    const std::optional<RouteProvider::IntermediateDirections> &guidanceDirections() const { return m_guidanceDirections; }
    double distanceToPoint(const Update &progress, qsizetype point) const;
    QGeoPositionInfo estimateInTunnel(const QGeoPositionInfo &fix, const Update &progress,
                                      const RouteProvider::Route &route, qint64 elapsedMs) const;
    Update advance(const QGeoPositionInfo &fix, const RouteProvider::Route &route, double arrivalDistance,
                   double recalcDistance = 0);

private:
    QList<double> m_remaining;
    QList<double> m_remainingTime;
    QGeoCoordinate m_previous;
    qsizetype m_node = 0;
    qsizetype m_step = 0;
    qsizetype m_guidanceStep = 0;
    std::optional<RouteProvider::IntermediateDirections> m_guidanceDirections;
    bool m_deviceHasBearing = false;
    QDateTime m_oppositeDirectionSince;
};
