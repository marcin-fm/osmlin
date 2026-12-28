#include "RouteCalculationScheduler.h"

RouteCalculationScheduler::RouteCalculationScheduler(QObject *parent) : QObject(parent)
{
    m_worker.setParent(this);
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        m_busy = false;
        if (m_completion == Completion::Replace) {
            emit replacementRequested();
            return;
        }
        if (m_completion == Completion::Publish)
            emit resultReady(m_worker.result());
    });
}

RouteCalculationScheduler::~RouteCalculationScheduler()
{
    cancelPendingAndDiscard();
    waitForFinished();
}

void RouteCalculationScheduler::schedule(Request request, const Factory &factory)
{
    // Never detach a running calculation: shutdown must join it before ReleaseCore.
    if (m_stopped)
        return;
    if (m_busy) {
        if (request == Request::Replan) {
            m_completion = Completion::Replace;
            discardCurrent();
        }
        return;
    }
    ++m_generation;
    // A reroute admitted during replacement dispatch must preserve the queued replan.
    if (request == Request::Replan || m_completion == Completion::Discard)
        m_completion = Completion::Publish;
    m_busy = true;
    m_progress = std::make_shared<RouteProvider::ApproximationProgress>();
    m_worker.setFuture(factory());
}
