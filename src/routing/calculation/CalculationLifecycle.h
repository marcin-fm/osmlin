#pragma once

#include "ArrivalRecalculation.h"
#include "RerouteLifecycle.h"
#include "RouteCalculationScheduler.h"
#include "routing/recovery/NavigationRecovery.h"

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

    struct ResetEffects {
        bool preservePublication;
        bool resuming;
        bool idle;
    };

    ResetEffects reset(bool stopping, bool clearing, bool calculating, bool guidanceActive)
    {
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
        if (guidanceChanged)
            reroute.cancel(scheduler);
    }

    RouteCalculationScheduler scheduler;
    ArrivalRecalculation arrival;
    RerouteLifecycle reroute;
    NavigationRecovery::GuidanceCalculation guidance;
};
