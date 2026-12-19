#include "RouteCalculationScheduler.h"

RouteCalculationScheduler::RouteCalculationScheduler(QObject *parent) : QObject(parent)
{
    m_worker.setParent(this);
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        m_busy = false;
        if (m_pending) {
            emit replacementRequested();
            return;
        }
        if (!m_discard)
            emit resultReady(m_worker.result());
    });
}

RouteCalculationScheduler::~RouteCalculationScheduler()
{
    waitForFinished();
}

void RouteCalculationScheduler::request(const Factory &factory)
{
    m_pending = m_busy;
    if (m_pending)
        return;
    start(factory);
}

void RouteCalculationScheduler::start(const Factory &factory)
{
    ++m_generation;
    m_discard = false;
    m_busy = true;
    m_worker.setFuture(factory());
}
