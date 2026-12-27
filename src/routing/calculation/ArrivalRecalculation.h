#pragma once

#include "routing/RouteProvider.h"
#include "routing/calculation/RouteResult.h"
#include "routing/progress/RouteProgressSession.h"
#include "routing/provider/TrackFollowingState.h"
#include "routing/recovery/NavigationRecovery.h"
#include "routing/stop-edit/RouteTargets.h"

#include <QGeoPositionInfo>
#include <optional>
#include <utility>

// Owns the arrival prompt and its continuation transaction. The scheduler
// decides which result is delivered; invalidating publication does not cancel it.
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

    bool pending() const { return m_pending; }
    QString error() const { return m_error; }
    bool setPending(bool pending)
    {
        if (m_pending == pending)
            return false;
        m_pending = pending;
        return true;
    }
    void setError(const QString &error) { m_error = error; }
    bool begin(bool hasTarget, bool hasFix, Snapshot snapshot)
    {
        if (!m_pending || !hasTarget || !hasFix)
            return false;
        m_snapshot = std::move(snapshot);
        m_error.clear();
        m_pending = false;
        return true;
    }
    bool begin(const RouteResult &result, const RouteTargets &targets,
               const TrackFollowingState &track, const RouteProgressSession &progress)
    {
        return begin(targets.destinationSet() || track.active(), progress.latestFix().isValid(),
                     {result.m_route, result.m_alternatives.choices(), targets.start(),
                      track.approachState().start(), targets.allStops()});
    }

    // Called after the pending notification: observers may have changed these inputs.
    bool prepareDeparture(RouteTargets &targets, TrackFollowingState &track,
                          const RouteProgressSession &progress)
    {
        const auto &fix = progress.latestFix();
        if (track.active())
            track.approachState().replaceStart(fix);
        else
            targets.chooseStart({fix.coordinate().longitude(), fix.coordinate().latitude()});
        if (progress.passed() <= 0)
            return false;
        targets.retainStops(progress.remainingStops(targets.allStops()));
        return true;
    }

    bool restore(Snapshot snapshot, const QString &error, RouteResult &result,
                 RouteTargets &targets, TrackFollowingState &track,
                 NavigationRecovery::GuidanceCalculation &guidance)
    {
        result.rollbackArrival(std::move(snapshot.route), std::move(snapshot.alternatives));
        const bool changed = targets.restoreDeparture(snapshot.start, std::move(snapshot.stops));
        track.approachState().replaceStart(snapshot.trackStart);
        guidance.rollbackArrival();
        m_error = error;
        return changed;
    }

    bool dismiss()
    {
        invalidatePublication();
        m_error.clear();
        return setPending(false);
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
        m_pending = false;
        m_error.clear();
    }
    quint64 publicationGeneration() const { return m_publicationGeneration; }
    bool publicationCurrent(quint64 generation) const { return generation == m_publicationGeneration; }

private:
    bool m_pending = false;
    QString m_error;
    std::optional<Snapshot> m_snapshot;
    quint64 m_publicationGeneration = 0;
};
