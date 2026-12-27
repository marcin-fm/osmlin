#pragma once

#include <QtGlobal>

// Owns the live guidance phase and the authority to publish work belonging to
// that phase. RoutePlanner performs the resulting side effects synchronously.
class LiveGuidance {
public:
    enum class Start { Ignore, Initialize, Resume };
    enum class Arrival { Complete, Confirm };
    enum class FailedCalculation { Ignore, PublishStopped };
    enum class ResetCalculation { PreservePlanning, Keep, Cancel };

    bool guiding() const { return m_phase == Phase::Guiding; }
    bool paused() const { return m_phase == Phase::Paused; }
    quint64 publication() const { return m_publication; }

    Start start(bool routeReady, bool publicTransport)
    {
        if (!routeReady || guiding() || publicTransport)
            return Start::Ignore;
        if (!paused())
            return Start::Initialize;
        return Start::Resume;
    }

    void beginInitialization() { ++m_publication; }
    void initialize(bool paused) { m_phase = paused ? Phase::Paused : Phase::Guiding; }
    void resume() { m_phase = Phase::Guiding; }

    bool canPause(bool arrivalPending) const
    {
        return guiding() && !arrivalPending;
    }

    void beginPause()
    {
        ++m_publication;
    }

    void pause()
    {
        m_phase = Phase::Paused;
    }

    void arrive() { m_phase = Phase::Inactive; }
    Arrival arrivalConfirmation(bool publicTransport, bool hasTarget) const
    {
        return !publicTransport && hasTarget ? Arrival::Confirm : Arrival::Complete;
    }

    FailedCalculation calculationFailed(bool quickAction)
    {
        if (!quickAction)
            return FailedCalculation::Ignore;
        m_phase = Phase::Inactive;
        return FailedCalculation::PublishStopped;
    }

    ResetCalculation beginReset(bool stopping, bool clearing, bool calculating, bool resuming)
    {
        const bool preservePlanning = stopping && calculating && !resuming && !guiding() && !paused();
        ++m_publication;
        if (resuming || clearing)
            return ResetCalculation::Cancel;
        return preservePlanning ? ResetCalculation::PreservePlanning : ResetCalculation::Keep;
    }
    void reset() { m_phase = Phase::Inactive; }

private:
    enum class Phase { Inactive, Guiding, Paused };
    Phase m_phase = Phase::Inactive;
    quint64 m_publication = 0;
};
