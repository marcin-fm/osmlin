#pragma once

#include <QList>
#include <QPointF>
#include <algorithm>

// Translates matcher-relative stop progress into the retained itinerary.
class StopProgress
{
public:
    qsizetype passed() const { return m_passed; }

    QList<QPointF> matcherStops(const QList<QPointF> &stops) const
    {
        return suffix(stops, m_routeBase);
    }

    QList<QPointF> remainingStops(const QList<QPointF> &stops, bool active = true) const
    {
        return active ? suffix(stops, m_passed) : stops;
    }

    void observe(qsizetype relativePassed, bool estimated, bool offRoute)
    {
        if (!estimated && !offRoute)
            m_passed = std::max(m_passed, m_routeBase + relativePassed);
    }

    void installRoute(qsizetype requestedStops) { m_routeBase = requestedStops; }
    void installFullRoute() { m_routeBase = 0; }
    void beginGuidance() { m_passed = m_routeBase; }
    void reset() { m_passed = m_routeBase = 0; }

private:
    friend class StopProgressTestAccess;
    static QList<QPointF> suffix(const QList<QPointF> &stops, qsizetype offset)
    {
        return stops.sliced(std::min(offset, stops.size()));
    }

    qsizetype m_passed = 0;
    qsizetype m_routeBase = 0;
};
