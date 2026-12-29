#pragma once

#include "RouteTargets.h"

// Owns the committed itinerary and its independent stop-edit transaction.
class RoutePlanningSession
{
public:
    enum class Edit { Rejected, Draft, Committed };

    struct Change {
        enum class Kind { Through, Draft, Insert, LiveStops };
        Kind kind;
        QList<StopEditTransaction::SelectedTarget> selected;
        bool changed = true;
        bool stopsChanged = false;
        bool endChanged = false;
        bool startChanged = false;

        bool advancesPublication() const { return kind != Kind::Through && changed; }
        bool publishesDraft() const { return kind == Kind::Draft; }
        bool checksThroughStops() const { return kind == Kind::Through; }
        bool publishesStops() const
        {
            return kind == Kind::Insert || kind == Kind::LiveStops
                || (kind == Kind::Draft && changed && stopsChanged);
        }
        bool publishesNextTarget() const
        {
            return kind == Kind::Insert || (kind == Kind::Draft && changed && endChanged);
        }
        bool calculates(bool pickingEndpoint) const
        {
            return kind == Kind::Through || kind == Kind::Insert
                || (kind == Kind::LiveStops && !pickingEndpoint)
                || (kind == Kind::Draft && changed && (startChanged || !pickingEndpoint));
        }
    };

    RouteTargets targets;
    StopEditTransaction draft;

    Change acceptThrough(RouteTargets accepted)
    {
        targets = std::move(accepted);
        Change change{Change::Kind::Through};
        change.selected.append({targets.end(), {}, false});
        const auto stops = targets.allStops();
        for (const auto &stop : stops)
            change.selected.append({stop, {}, false});
        return change;
    }

    std::optional<Change> acceptDraft(const StopEditTransaction::Snapshot &current)
    {
        if (!draft.active() || !draft.matches(current))
            return std::nullopt;
        auto delta = draft.delta(current);
        if (delta.changed())
            targets.commitDraft(delta);
        draft.clear();
        Change change{Change::Kind::Draft};
        change.selected = delta.selectedTargets;
        change.changed = delta.changed();
        change.stopsChanged = delta.stopsDiffer;
        change.endChanged = delta.endChanged;
        change.startChanged = delta.startChanged;
        return change;
    }

    Edit insert(const QPointF &point, int position, const QString &name, bool address, bool hasStart)
    {
        if (draft.active())
            return draft.insert(point, position, name, address) ? Edit::Draft : Edit::Rejected;
        if (!targets.insertWaypoint(point, position, hasStart))
            return Edit::Rejected;
        targets.setStopName(point, name);
        return Edit::Committed;
    }

    static Change inserted(const QPointF &point, const QString &name, bool address)
    {
        Change change{Change::Kind::Insert};
        change.selected.append({point, name, address});
        return change;
    }

    static Change liveStops() { return {Change::Kind::LiveStops}; }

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
