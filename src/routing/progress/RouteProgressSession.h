#pragma once

#include "routing/RouteProgress.h"

// Owns the matcher's measured state and the independently projected display state.
class RouteProgressSession
{
public:
    void initialize(const RouteProvider::Route &route, const QList<QPointF> &stops)
    {
        m_matcher.reset(route, stops);
        m_latestFix = {};
        m_progressFix = {};
        m_latestProgress = {};
        m_latestMeasuredProgress = {};
    }

    void reroute(const RouteProvider::Route &route, const QList<QPointF> &stops)
    {
        m_matcher.reset(route, stops);
        m_latestProgress = {};
        m_latestMeasuredProgress = {};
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
    RouteProgress m_matcher;
    QGeoPositionInfo m_latestFix;
    QGeoPositionInfo m_progressFix;
    RouteProgress::Update m_latestProgress;
    RouteProgress::Update m_latestMeasuredProgress;
};
