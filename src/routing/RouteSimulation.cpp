#include "RouteSimulation.h"

#include <algorithm>
#include <cmath>

namespace {
QGeoCoordinate coordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}
}

RouteSimulation::TimedGpxFix RouteSimulation::prepareTimedGpxFix(
    QGeoPositionInfo fix, const QGeoPositionInfo *previous, const QGeoPositionInfo *next, double speedup)
{
    const auto recordedTime = fix.timestamp();
    if (previous) {
        const auto distance = previous->coordinate().distanceTo(fix.coordinate());
        const auto elapsed = std::abs(previous->timestamp().msecsTo(recordedTime)) / 1000.0;
        if (!fix.hasAttribute(QGeoPositionInfo::GroundSpeed) && elapsed > 0)
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, distance / elapsed * speedup);
        if (!fix.hasAttribute(QGeoPositionInfo::Direction) && distance > 3)
            fix.setAttribute(QGeoPositionInfo::Direction, previous->coordinate().azimuthTo(fix.coordinate()));
    }
    if (!fix.hasAttribute(QGeoPositionInfo::HorizontalAccuracy))
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
    int interval = intervalMs;
    if (next && recordedTime.isValid()) {
        const auto nextTime = next->timestamp();
        if (nextTime.isValid())
            interval = int(std::clamp<qint64>(std::abs(recordedTime.msecsTo(nextTime)), 1, 86400000));
    }
    return {fix, interval};
}

void RouteSimulation::start(const QList<QPointF> &points, Mode mode,
                            int speedKmh, const QList<double> &edgeSpeeds,
                            const QList<qsizetype> &trafficLights)
{
    m_points = points;
    m_edgeSpeeds = edgeSpeeds;
    m_trafficLights = trafficLights;
    m_mode = mode;
    m_fixedStep = std::clamp(speedKmh, minimumSpeedKmh, maximumSpeedKmh) / 3.6 * (intervalMs / 1000.0);
    m_nextPoint = 0;
    m_current = {};
    m_reachedSecondPoint = false;
    m_step = 0;
    m_stopDelay = 0;
}

QGeoPositionInfo RouteSimulation::next(const QDateTime &time)
{
    if (m_stopDelay > 0) {
        --m_stopDelay;
        QGeoPositionInfo fix(m_current, time);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
        return fix;
    }
    if (m_nextPoint >= m_points.size())
        return {};

    const auto target = coordinate(m_points.at(m_nextPoint));
    const auto previous = m_current;
    const double remaining = previous.distanceTo(target);
    if (previous.isValid() && remaining - m_step > 0.01) {
        m_current = previous.atDistanceAndAzimuth(m_step, previous.azimuthTo(target));
    } else {
        m_current = target;
        m_reachedSecondPoint = previous.isValid();
        bool stopAtLight = previous.isValid() && m_mode == Realistic
            && m_trafficLights.contains(m_nextPoint);
        // Skip repeated vertices, otherwise a short edge could stall the preview.
        do {
            ++m_nextPoint;
            if (previous.isValid() && m_mode == Realistic && m_nextPoint < m_points.size()
                && m_points.at(m_nextPoint) == m_points.at(m_nextPoint - 1)
                && m_trafficLights.contains(m_nextPoint))
                stopAtLight = true;
        } while (m_nextPoint < m_points.size() && m_points.at(m_nextPoint) == m_points.at(m_nextPoint - 1));
        if (m_nextPoint < m_points.size()) {
            if (m_mode == FixedSpeed) {
                m_step = m_fixedStep;
            } else {
                m_step = std::max(20.0, m_current.distanceTo(coordinate(m_points.at(m_nextPoint))) / 2);
                if (m_mode == Realistic) {
                    constexpr double fallbackSpeed = 40.0 / 3.6;
                    const double edgeSpeed = m_edgeSpeeds.value(m_nextPoint - 1, fallbackSpeed);
                    const double speed = edgeSpeed > 0 ? edgeSpeed : fallbackSpeed;
                    m_step = std::min(m_step, speed * (intervalMs / 1000.0));
                }
            }
        }
        if (stopAtLight)
            m_stopDelay = 5;
    }

    const auto travelled = previous.distanceTo(m_current);
    QGeoPositionInfo fix(m_current, time);
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, m_stopDelay ? 0 : travelled / (intervalMs / 1000.0));
    if (travelled > 3 && !m_stopDelay)
        fix.setAttribute(QGeoPositionInfo::Direction, previous.azimuthTo(m_current));
    return fix;
}
