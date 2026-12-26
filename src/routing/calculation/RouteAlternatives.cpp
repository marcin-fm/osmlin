#include "RouteAlternatives.h"

#include <utility>

void RouteAlternatives::install(RouteProvider::Route &route)
{
    m_choices.clear();
    m_index = 0;
    if (route.error.isEmpty() && !route.alternatives.isEmpty()) {
        auto alternatives = std::move(route.alternatives);
        m_choices.append(route);
        m_choices.append(alternatives);
    }
}

bool RouteAlternatives::select(int index, bool permitted, RouteProvider::Route &route)
{
    if (!permitted || index < 0 || index >= m_choices.size() || index == m_index)
        return false;
    m_index = index;
    route = m_choices.at(index);
    return true;
}
