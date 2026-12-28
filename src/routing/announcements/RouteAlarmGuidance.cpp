#include "routing/announcements/RouteAlarmGuidance.h"

#include <QGeoCoordinate>
#include <QList>
#include <QPointF>

// Keep shared snapshots so a replacement or a write detaching either list
// invalidates the indexes, even when both routes have the same lengths.
struct RouteAlarmGuidance::AlarmIndex {
    QList<QPointF> points;
    QList<RouteProvider::Alarm> alarms;
    QSet<qsizetype> duplicates;
};

QSet<qsizetype> RouteAlarmGuidance::duplicateIndexes(const RouteProvider::Route &route) const
{
    if (m_index && m_index->points.isSharedWith(route.points) && m_index->alarms.isSharedWith(route.alarms))
        return m_index->duplicates;
    auto snapshot = std::make_shared<AlarmIndex>();
    snapshot->points = route.points;
    snapshot->alarms = route.alarms;
    // Compare each camera or railway crossing with the last accepted alarm in its group.
    std::optional<QGeoCoordinate> previousCamera;
    std::optional<QGeoCoordinate> previousRailway;
    for (qsizetype index = 0; index < route.alarms.size(); ++index) {
        const auto &alarm = route.alarms.at(index);
        const bool camera = alarm.type == RouteProvider::AlarmType::SpeedCamera
            || alarm.type == RouteProvider::AlarmType::RedLightCamera;
        const bool railway = alarm.type == RouteProvider::AlarmType::RailwayCrossing;
        if ((!camera && !railway) || alarm.first < 0 || alarm.last < alarm.first
            || alarm.last >= route.points.size())
            continue;
        const auto point = route.points.at(alarm.first);
        const QGeoCoordinate location(point.y(), point.x());
        if (!location.isValid())
            continue;
        auto &previous = camera ? previousCamera : previousRailway;
        if (previous && previous->distanceTo(location) < (camera ? 150.0 : 50.0))
            snapshot->duplicates.insert(index);
        else
            previous = location;
    }
    m_index = snapshot;
    return snapshot->duplicates;
}

std::optional<RouteProvider::AlarmType> RouteAlarmGuidance::update(
    const RouteProvider::Route &route, const RouteProgress &matcher, const RouteProgress::Update &progress,
    qint64 timestamp, double longRadius, double shortRadius, const Preferences &preferences)
{
    const auto &alarms = route.alarms;
    const auto duplicates = duplicateIndexes(route);
    std::optional<RouteProvider::AlarmType> selected;
    using AlarmType = RouteProvider::AlarmType;
    for (auto index = m_next; index < alarms.size(); ++index) {
        const auto &alarm = alarms.at(index);
        if (m_seen.contains(index))
            continue;
        if (duplicates.contains(index)) {
            m_seen.insert(index);
            continue;
        }
        if (alarm.first < 0 || alarm.last < alarm.first || alarm.last >= route.points.size()) {
            m_seen.insert(index);
            continue;
        }
        if (alarm.last <= progress.matchedEdge
            || (alarm.type == AlarmType::Tunnel && alarm.terminalTunnel && alarm.first < progress.currentNode)) {
            m_seen.insert(index);
            continue;
        }
        if (alarm.type == AlarmType::Tunnel && !alarm.terminalTunnel && alarm.first > progress.currentNode
            && alarm.last > progress.currentNode)
            continue;
        const double distance = matcher.distanceToPoint(progress, alarm.first);
        if (distance > longRadius)
            break;
        const bool shortWarning = alarm.type == AlarmType::TrafficCalming || alarm.type == AlarmType::Hazard;
        const bool roundaboutPedestrian = alarm.type == AlarmType::PedestrianCrossing && index > 0
            && progress.immediateStep >= 0 && progress.immediateStep < route.steps.size()
            && (route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNDB"))
                || route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNLB")));
        if ((shortWarning || roundaboutPedestrian) && distance > shortRadius)
            continue;
        m_seen.insert(index);

        bool enabled = preferences.traffic;
        switch (alarm.type) {
        case AlarmType::SpeedCamera:
        case AlarmType::RedLightCamera:
            enabled = preferences.cameras;
            break;
        case AlarmType::PedestrianCrossing:
            enabled = preferences.pedestrians;
            break;
        case AlarmType::Tunnel:
            enabled = preferences.tunnels;
            break;
        default:
            break;
        }
        if (!preferences.audible || !enabled)
            continue;
        if (shortWarning) {
            auto prior = m_recent.find(alarm.type);
            if (prior != m_recent.end()) {
                if (timestamp < prior->second)
                    prior->second = timestamp;
                const auto [point, time] = *prior;
                const auto location = route.points.at(alarm.first);
                const auto previous = route.points.at(point);
                if (timestamp - time < 30'000 || QGeoCoordinate(location.y(), location.x())
                        .distanceTo({previous.y(), previous.x()}) <= shortRadius)
                    continue;
            }
        }
        // Mark every eligible alarm, but dispatch only the first in this update.
        if (selected)
            continue;
        if (shortWarning)
            m_recent.insert(alarm.type, {alarm.first, timestamp});
        selected = alarm.type;
    }
    while (m_seen.remove(m_next))
        ++m_next;
    return selected;
}

void RouteAlarmGuidance::reset()
{
    m_next = 0;
    m_seen.clear();
    m_recent.clear();
}

void RouteAlarmGuidance::clearIndex()
{
    m_index.reset();
}
