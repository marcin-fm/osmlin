#pragma once

#include "ArrivalRecalculation.h"
#include "RerouteLifecycle.h"
#include "RouteCalculationScheduler.h"
#include "routing/recovery/NavigationRecovery.h"
#include "routing/guidance/LiveGuidance.h"

// Owns scheduling and the logical calculation transaction; the planner publishes effects.
class CalculationLifecycle
{
public:
    enum class Outcome { Rollback, Reroute, Install };
    struct Completion {
        Outcome outcome;
        std::optional<ArrivalRecalculation::Snapshot> previous;
    };

    // Reroutes have already passed the busy/eligibility check. A replacement
    // may still be pending while the finished signal is being dispatched.
    void schedule(const RouteCalculationScheduler::Factory &factory, bool replacementRequest)
    {
        if (replacementRequest) {
            if (scheduler.busy()) {
                scheduler.replaceWhenFinished();
                return;
            }
            scheduler.publish();
        }
        scheduler.start(factory);
    }

    bool beginCalculation()
    {
        arrival.invalidatePublication();
        return !guidance.resuming();
    }

    Completion classifyCompletion(bool failed)
    {
        auto completion = arrival.complete(failed);
        if (completion.outcome == ArrivalRecalculation::Outcome::Rollback)
            return {Outcome::Rollback, std::move(completion.previous)};
        return {reroute.active() ? Outcome::Reroute : Outcome::Install, std::nullopt};
    }

    const LiveGuidance &live() const { return m_live; }

    LiveGuidance::Start startGuidance(bool routeReady, bool publicTransport) const
    {
        if (!routeReady || m_live.guiding() || publicTransport)
            return LiveGuidance::Start::Ignore;
        return m_live.paused() ? LiveGuidance::Start::Resume : LiveGuidance::Start::Initialize;
    }

    void beginInitialization() { m_live.beginInitialization(); }

    LiveGuidance::FailedCalculation calculationFailed(bool quickAction)
    {
        return m_live.calculationFailed(quickAction);
    }

    void resumeGuidance()
    {
        arrival.invalidatePublication();
        m_live.resume();
    }

    void finishInitialization(bool paused)
    {
        reroute.resetRetry();
        m_live.initialize(paused);
    }

    bool beginPause()
    {
        if (!m_live.canPause(arrival.pending()))
            return false;
        m_live.beginPause();
        return true;
    }

    void finishPause()
    {
        m_live.pause();
        guidance.pause();
        reroute.cancel(scheduler);
    }

    void arrive()
    {
        reroute.cancel(scheduler);
        m_live.arrive();
    }

    bool restoreArrival(ArrivalRecalculation::Snapshot snapshot, const QString &error,
                        RouteResult &result, RouteTargets &targets, TrackFollowingState &track)
    {
        return arrival.restore(std::move(snapshot), error, result, targets, track, guidance);
    }

    struct ResetEffects {
        bool preservePublication;
        bool resuming;
        bool idle;
    };

    ResetEffects reset(bool stopping, bool clearing, bool calculating, bool guidanceActive)
    {
        m_live.beginReset();
        const bool resuming = guidance.resuming();
        const bool preserve = stopping && calculating && !resuming && !guidanceActive;
        const bool cancel = resuming || clearing;
        arrival.cancel();
        if (cancel) {
            guidance = {};
            scheduler.cancelPendingAndDiscard();
        }
        return {preserve, resuming, cancel && (calculating || clearing)};
    }

    void resetPresentation(bool guidanceChanged)
    {
        if (guidanceChanged) {
            m_live.reset();
            reroute.cancel(scheduler);
        }
    }

    RouteCalculationScheduler scheduler;
    ArrivalRecalculation arrival;
    RerouteLifecycle reroute;
    NavigationRecovery::GuidanceCalculation guidance;

private:
    LiveGuidance m_live;
};
