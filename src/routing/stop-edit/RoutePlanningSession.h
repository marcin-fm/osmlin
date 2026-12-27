#pragma once

#include "RouteTargets.h"

// Owns the committed itinerary and its independent stop-edit transaction.
class RoutePlanningSession
{
public:
    enum class Edit { Rejected, Draft, Committed };

    RouteTargets targets;
    StopEditTransaction draft;

    std::optional<StopEditTransaction::Delta> acceptDraft(const StopEditTransaction::Snapshot &current)
    {
        if (!draft.active() || !draft.matches(current))
            return std::nullopt;
        auto delta = draft.delta(current);
        if (delta.changed())
            targets.commitDraft(delta);
        draft.clear();
        return delta;
    }

    Edit insert(const QPointF &point, int position, const QString &name, bool address, bool hasStart)
    {
        if (draft.active())
            return draft.insert(point, position, name, address) ? Edit::Draft : Edit::Rejected;
        return targets.insertWaypoint(point, position, hasStart) ? Edit::Committed : Edit::Rejected;
    }

    Edit move(int from, int to)
    {
        if (draft.active())
            return draft.move(from, to) ? Edit::Draft : Edit::Rejected;
        return targets.moveWaypoint(from, to) ? Edit::Committed : Edit::Rejected;
    }

    Edit remove(int index)
    {
        if (draft.active())
            return draft.remove(index) ? Edit::Draft : Edit::Rejected;
        return targets.removeWaypoint(index) ? Edit::Committed : Edit::Rejected;
    }
};
