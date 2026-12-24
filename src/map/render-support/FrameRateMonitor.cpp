#include "map/render-support/FrameRateMonitor.h"

#include <utility>

FrameRateMonitor::FrameRateMonitor(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &FrameRateMonitor::sample);
}

void FrameRateMonitor::setEnabled(bool enabled)
{
    if (this->enabled() == enabled)
        return;
    if (enabled) {
        m_counter = std::make_shared<std::atomic_uint>(0);
        m_sample.start();
        m_timer.start();
    } else {
        m_timer.stop();
        m_counter.reset();
        if (std::exchange(m_rate, 0.0) != 0)
            emit rateChanged();
    }
}

void FrameRateMonitor::sample()
{
    sampleElapsed(m_sample.restart());
}

void FrameRateMonitor::sampleElapsed(qint64 elapsed)
{
    const auto frames = m_counter->exchange(0, std::memory_order_relaxed);
    const double rate = elapsed > 0 ? qRound(10000.0 * frames / elapsed) / 10.0 : 0.0;
    if (rate == m_rate)
        return;
    m_rate = rate;
    emit rateChanged();
}
