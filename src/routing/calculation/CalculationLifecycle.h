#pragma once

#include "ArrivalRecalculation.h"
#include "RerouteLifecycle.h"
#include "RouteCalculationScheduler.h"
#include "routing/recovery/NavigationRecovery.h"
#include "routing/guidance/LiveGuidance.h"

struct RouteCalculationSources;

// Owns scheduling and the logical calculation transaction; the planner publishes effects.
class CalculationLifecycle
{
public:
    enum class Outcome { Rollback, Reroute, Install };
    struct Completion {
        Outcome outcome;
        std::optional<ArrivalRecalculation::Snapshot> previous;
    };

    void scheduleRequest(const RouteCalculationSources &sources, std::optional<QPointF> rerouteStart);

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

    void restoreGuidance(bool paused) { guidance.restore(paused); }
    void retargetGuidance(bool paused) { guidance.retarget(paused); }
    void rollbackGuidanceArrival() { guidance.rollbackArrival(); }
    void guidanceAfterArrival() { guidance.afterArrival(); }
    bool resumingGuidance() const { return guidance.resuming(); }
    bool quickActionGuidance() const { return guidance.quickAction(); }
    bool guidanceIntentPaused() const { return guidance.paused(); }

    struct GuidanceCompletion {
        bool ready;
        bool paused;
        bool quickAction;
    };
    std::optional<GuidanceCompletion> takeGuidanceCompletion(bool ready)
    {
        if (!guidance.resuming())
            return std::nullopt;
        const auto intent = std::exchange(guidance, GuidanceCalculation{});
        return GuidanceCompletion{ready, intent.paused(), intent.quickAction()};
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
        const bool changed = arrival.restore(std::move(snapshot), error, result, targets, track);
        guidance.rollbackArrival();
        return changed;
    }

    struct ResetEffects {
        bool preservePublication;
        bool guidanceActive;
        bool notifyStateEarly;
        bool idle;
    };

    ResetEffects reset(bool stopping, bool clearing, bool calculating)
    {
        const bool guidanceActive = m_live.guiding() || m_live.paused();
        m_live.beginReset();
        const bool resuming = guidance.resuming();
        const bool preserve = stopping && calculating && !resuming && !guidanceActive;
        const bool cancel = resuming || clearing;
        arrival.cancel();
        if (cancel) {
            guidance = {};
            scheduler.cancelPendingAndDiscard();
        }
        return {preserve, guidanceActive, resuming && calculating, cancel && (calculating || clearing)};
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

private:
    // A quick action can supersede an outstanding arrival calculation. Rollback
    // cancels the resume request without consuming the quick-action fix policy.
    class GuidanceCalculation {
    public:
        void restore(bool paused) { begin(Resume, paused); }
        void afterArrival() { begin(Resume, false); }
        void retarget(bool paused) { begin(QuickAction, paused); }
        void rollbackArrival() { m_purpose = quickAction() ? RolledBackQuickAction : Planning; }
        void pause()
        {
            if (quickAction())
                m_paused = true;
        }
        bool resuming() const { return m_purpose != Planning && m_purpose != RolledBackQuickAction; }
        bool quickAction() const { return m_purpose == QuickAction || m_purpose == RolledBackQuickAction; }
        bool paused() const { return m_paused; }

    private:
        enum Purpose { Planning, Resume, QuickAction, RolledBackQuickAction };
        void begin(Purpose purpose, bool paused)
        {
            m_purpose = quickAction() ? QuickAction : purpose;
            m_paused = paused;
        }
        Purpose m_purpose = Planning;
        bool m_paused = false;
    };
    GuidanceCalculation guidance;
    LiveGuidance m_live;
};
