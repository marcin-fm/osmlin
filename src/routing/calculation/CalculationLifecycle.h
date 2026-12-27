#pragma once

#include "ArrivalRecalculation.h"
#include "RerouteLifecycle.h"
#include "routing/recovery/NavigationRecovery.h"

// Owns the logical calculation transaction, not worker scheduling or publication.
class CalculationLifecycle
{
public:
    enum class Outcome { Rollback, Reroute, Install };
    struct Completion {
        Outcome outcome;
        std::optional<ArrivalRecalculation::Snapshot> previous;
    };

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

    // Stopping guidance can preserve an ordinary planning request.
    void cancel(bool cancelGuidance)
    {
        arrival.cancel();
        if (cancelGuidance)
            guidance = {};
    }

    ArrivalRecalculation arrival;
    RerouteLifecycle reroute;
    NavigationRecovery::GuidanceCalculation guidance;
};
