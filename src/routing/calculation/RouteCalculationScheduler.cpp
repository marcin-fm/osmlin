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
    waitForFinished();
}

void RouteCalculationScheduler::request(const Factory &factory)
{
    if (m_busy) {
        m_completion = Completion::Replace;
        return;
    }
    m_completion = Completion::Publish;
    start(factory);
}

void RouteCalculationScheduler::start(const Factory &factory)
{
    ++m_generation;
    if (m_completion == Completion::Discard)
        m_completion = Completion::Publish;
    m_busy = true;
    m_worker.setFuture(factory());
}
