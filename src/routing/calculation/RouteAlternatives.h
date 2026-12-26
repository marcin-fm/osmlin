#pragma once

#include "routing/RouteProvider.h"

#include <utility>

// Owns the alternatives offered by a full calculation and their selection.
// Clearing or restoring choices deliberately leaves the selected index intact,
// matching the planner's existing arrival rollback and reset behavior.
class RouteAlternatives
{
public:
    void install(RouteProvider::Route &route);
    void clear() { m_choices.clear(); }
    void restore(QList<RouteProvider::Route> choices) { m_choices = std::move(choices); }
    bool select(int index, bool permitted, RouteProvider::Route &route);

    int index() const { return m_index; }
    const QList<RouteProvider::Route> &choices() const { return m_choices; }

private:
    QList<RouteProvider::Route> m_choices;
    int m_index = 0;
};
