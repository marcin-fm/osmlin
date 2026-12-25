#pragma once

#include "routing/RouteProgress.h"

#include <algorithm>

// Owns route matching and the retained itinerary's stop-progress state.
class RouteProgressSession
{
public:
    void initialize(const RouteProvider::Route &route, const QList<QPointF> &allStops)
    {
        m_matcher.reset(route, suffix(allStops, m_routeBase));
        m_latestFix = {};
        m_progressFix = {};
        m_latestProgress = {};
        m_latestMeasuredProgress = {};
    }

    void reroute(const RouteProvider::Route &route, const QList<QPointF> &allStops,
                 qsizetype requestedStops)
    {
        m_routeBase = requestedStops;
        m_matcher.reset(route, suffix(allStops, m_routeBase));
        m_latestProgress = {};
        m_latestMeasuredProgress = {};
    }

    qsizetype passed() const { return m_passed; }
    QList<QPointF> remainingStops(const QList<QPointF> &stops, bool active = true) const
    {
        return active ? suffix(stops, m_passed) : stops;
    }
    void observeStops(qsizetype relativePassed, bool estimated, bool offRoute)
    {
        if (!estimated && !offRoute)
            m_passed = std::max(m_passed, m_routeBase + relativePassed);
    }
    void installFullRoute() { m_routeBase = 0; }
    void beginGuidance() { m_passed = m_routeBase; }
    void resetStops() { m_passed = m_routeBase = 0; }
    qsizetype matcherStopCount(const QList<QPointF> &allStops) const
    {
        return suffix(allStops, m_routeBase).size();
    }
    void acceptFix(const QGeoPositionInfo &fix) { m_latestFix = fix; }

    const RouteProgress::Update &advance(const QGeoPositionInfo &fix, bool estimated,
                                         const RouteProvider::Route &route,
                                         double arrivalDistance, double recalcDistance)
    {
        m_progressFix = fix;
        if (estimated) {
            auto projected = m_matcher;
            m_latestProgress = projected.advance(fix, route, arrivalDistance, recalcDistance);
            m_latestProgress.arrived = false;
            m_latestProgress.turnAround = false;
        } else {
            m_latestFix = fix;
            m_latestProgress = m_matcher.advance(fix, route, arrivalDistance, recalcDistance);
            m_latestMeasuredProgress = m_latestProgress;
        }
        return m_latestProgress;
    }

    QGeoPositionInfo &latestFix() { return m_latestFix; }
    const QGeoPositionInfo &latestFix() const { return m_latestFix; }
    const QGeoPositionInfo &progressFix() const { return m_progressFix; }
    RouteProgress::Update &latest() { return m_latestProgress; }
    const RouteProgress::Update &latest() const { return m_latestProgress; }
    RouteProgress::Update &measured() { return m_latestMeasuredProgress; }
    const RouteProgress::Update &measured() const { return m_latestMeasuredProgress; }
    RouteProgress &matcher() { return m_matcher; }
    const RouteProgress &matcher() const { return m_matcher; }

private:
    friend class StopProgressTestAccess;

    static QList<QPointF> suffix(const QList<QPointF> &stops, qsizetype offset)
    {
        return stops.sliced(std::min(offset, stops.size()));
    }

    RouteProgress m_matcher;
    QGeoPositionInfo m_latestFix;
    QGeoPositionInfo m_progressFix;
    RouteProgress::Update m_latestProgress;
    RouteProgress::Update m_latestMeasuredProgress;
    qsizetype m_passed = 0;
    qsizetype m_routeBase = 0;
};
