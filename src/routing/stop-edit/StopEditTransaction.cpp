#include "StopEditTransaction.h"

#include "routing/ordering/RouteStopOrder.h"

#include <algorithm>

void StopEditTransaction::begin(const Snapshot &snapshot)
{
    m_active = true;
    m_original = snapshot;
    m_stops = snapshot.stops;
    m_start = snapshot.hasStart ? std::optional{snapshot.start} : std::nullopt;
    m_end = snapshot.end;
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
        && current.destinationSet == m_original.destinationSet && current.hasStart == m_original.hasStart;
}

void StopEditTransaction::insert(const QPointF &point, int position, const QString &name, bool address)
{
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
}

void StopEditTransaction::remove(int index)
{
    const auto removed = m_stops.takeAt(index);
    if (!m_stops.contains(removed)) {
        m_stopNames.removeIf([&removed](const auto &entry) { return entry.first == removed; });
        m_addressStops.removeAll(removed);
    }
}

void StopEditTransaction::move(int from, int to)
{
    m_stops.move(from, to);
}

bool StopEditTransaction::sortByDistance(const QGeoCoordinate &resolvedStart)
{
    return RouteStopOrder::improve(m_stops, resolvedStart, m_end);
}

void StopEditTransaction::replaceEndpoint(const QPointF &point, bool replaceStart, const QString &name, bool address)
{
    if (replaceStart)
        m_start = point;
    else {
        m_end = point;
        m_endName = name;
        m_endAddress = address;
    }
}

StopEditTransaction::Delta StopEditTransaction::delta(const Snapshot &current) const
{
    Delta result{current.stops != m_stops,
                 bool(m_start && (!m_original.hasStart || *m_start != current.start)),
                 current.end != m_end, m_stops, m_start, m_end, {}};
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
