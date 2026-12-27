#pragma once

#include "RouteAlternatives.h"

#include <utility>

// Owns the currently published route and its alternative and transit choices.
class RouteResult
{
public:
    void installFull(const RouteProvider::Route &route)
    {
        m_route = route;
        m_alternatives.install(m_route);
        m_transitIndex = 0;
    }

    void installReroute(RouteProvider::Route route) { m_route = std::move(route); }

    void clear()
    {
        m_route = {};
        m_alternatives.clear();
    }

    void rollbackArrival(RouteProvider::Route route, QList<RouteProvider::Route> alternatives)
    {
        m_route = std::move(route);
        m_alternatives.restore(std::move(alternatives));
    }

    bool selectAlternative(int index, bool permitted)
    {
        return m_alternatives.select(index, permitted, m_route);
    }

    bool selectTransit(int index)
    {
        if (index < 0 || index >= m_route.transit.size() || index == m_transitIndex)
            return false;
        m_transitIndex = index;
        return true;
    }

    RouteProvider::Route m_route;
    RouteAlternatives m_alternatives;
    int m_transitIndex = 0;
};
