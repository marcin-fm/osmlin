#pragma once

#include "routing/RouteProvider.h"

#include <QGeoPositionInfo>
#include <optional>
#include <utility>

// The scheduler decides which result is delivered. This transaction classifies
// only delivered results and does not cancel a calculation on publication invalidation.
class ArrivalRecalculation
{
public:
    struct Snapshot {
        RouteProvider::Route route;
        QList<RouteProvider::Route> alternatives;
        QPointF start;
        QGeoPositionInfo trackStart;
        QList<QPointF> stops;
    };
    enum class Outcome { Ordinary, Continue, Rollback };
    struct Completion {
        Outcome outcome;
        std::optional<Snapshot> previous;
    };

    bool begin(bool pending, bool hasTarget, bool hasFix, Snapshot snapshot)
    {
        if (!pending || !hasTarget || !hasFix)
            return false;
        m_snapshot = std::move(snapshot);
        return true;
    }

    Completion complete(bool failed)
    {
        if (!m_snapshot)
            return {Outcome::Ordinary, std::nullopt};
        auto previous = std::exchange(m_snapshot, std::nullopt);
        if (failed)
            return {Outcome::Rollback, std::move(previous)};
        return {Outcome::Continue, std::nullopt};
    }

    void invalidatePublication() { ++m_publicationGeneration; }
    void cancel()
    {
        invalidatePublication();
        m_snapshot.reset();
    }
    quint64 publicationGeneration() const { return m_publicationGeneration; }
    bool publicationCurrent(quint64 generation) const { return generation == m_publicationGeneration; }

private:
    std::optional<Snapshot> m_snapshot;
    quint64 m_publicationGeneration = 0;
};
