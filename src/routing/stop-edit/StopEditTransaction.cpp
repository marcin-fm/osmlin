#include "StopEditTransaction.h"

#include "routing/ordering/RouteStopOrder.h"

#include <algorithm>

void StopEditTransaction::begin(const Snapshot &snapshot)
{
    m_active = true;
    m_original = snapshot;
    m_stops = snapshot.stops;
    m_stopNames = snapshot.stopNames;
    m_start = snapshot.hasStart ? std::optional{snapshot.start} : std::nullopt;
    m_end = snapshot.end;
}

QString StopEditTransaction::stopName(const QPointF &point) const
{
    const auto named = std::find_if(m_stopNames.cbegin(), m_stopNames.cend(),
        [&point](const auto &entry) { return entry.first == point; });
    return named == m_stopNames.cend() ? QString{} : named->second;
}

void StopEditTransaction::clear()
{
    m_active = false;
    m_start.reset();
    m_stops.clear();
    m_stopNames.clear();
    m_addressStops.clear();
    m_endName.clear();
    m_endAddress = false;
    m_original.stops.clear();
}

bool StopEditTransaction::matches(const Snapshot &current) const
{
    return current.stops == m_original.stops && current.start == m_original.start
        && current.end == m_original.end && current.profile == m_original.profile
        && current.destinationSet == m_original.destinationSet && current.hasStart == m_original.hasStart
        && current.stopNames == m_original.stopNames;
}

bool StopEditTransaction::insert(const QPointF &point, int position, const QString &name, bool address)
{
    if (!m_active || !m_original.destinationSet || !QGeoCoordinate(point.y(), point.x()).isValid()
        || position < 0 || position > 2 || m_stops.contains(point)
        || (m_start && *m_start == point) || point == m_end)
        return false;
    if (position == 0)
        m_stops.prepend(point);
    else if (position == 1)
        m_stops.append(point);
    else {
        if (!m_endName.isEmpty() && !m_stops.contains(m_end))
            m_stopNames.append({m_end, m_endName});
        if (m_endAddress && !m_addressStops.contains(m_end))
            m_addressStops.append(m_end);
        m_endName = name;
        m_endAddress = address;
        m_stops.append(m_end);
        m_end = point;
    }
    if (position != 2 && !name.isEmpty())
        m_stopNames.append({point, name});
    if (position != 2 && address)
        m_addressStops.append(point);
    return true;
}

bool StopEditTransaction::remove(int index)
{
    if (!m_active || index < 0 || index >= m_stops.size())
        return false;
    const auto removed = m_stops.takeAt(index);
    if (!m_stops.contains(removed)) {
        m_stopNames.removeIf([&removed](const auto &entry) { return entry.first == removed; });
        m_addressStops.removeAll(removed);
    }
    return true;
}

bool StopEditTransaction::move(int from, int to)
{
    if (!m_active || from < 0 || from >= m_stops.size() || to < 0 || to >= m_stops.size() || from == to)
        return false;
    m_stops.move(from, to);
    return true;
}

bool StopEditTransaction::sortByDistance(const QGeoCoordinate &resolvedStart)
{
    if (!m_active || m_stops.size() < 2)
        return false;
    return RouteStopOrder::improve(m_stops, resolvedStart, m_end);
}

bool StopEditTransaction::replaceEndpoint(const QPointF &point, bool replaceStart, const QString &name, bool address)
{
    if (!m_active || !m_original.destinationSet || !QGeoCoordinate(point.y(), point.x()).isValid())
        return false;
    if (replaceStart)
        m_start = point;
    else {
        m_end = point;
        m_endName = name;
        m_endAddress = address;
    }
    return true;
}

StopEditTransaction::Delta StopEditTransaction::delta(const Snapshot &current) const
{
    Delta result{current.stops != m_stops || current.stopNames != m_stopNames,
                 bool(m_start && (!m_original.hasStart || *m_start != current.start)),
                 current.end != m_end, m_stops, m_start, m_end, {}, m_stopNames};
    if (!result.changed())
        return result;
    if (result.endChanged)
        result.selectedTargets.append({m_end, m_endName, m_endAddress});
    for (const auto &stop : m_stops) {
        if (current.stops.contains(stop) || stop == current.end)
            continue;
        const auto named = std::find_if(m_stopNames.cbegin(), m_stopNames.cend(),
            [&stop](const auto &entry) { return entry.first == stop; });
        result.selectedTargets.append({stop, named == m_stopNames.cend() ? QString{} : named->second,
                                      m_addressStops.contains(stop)});
    }
    return result;
}
