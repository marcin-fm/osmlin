#include "TrackSlopeDisplay.h"
#include "tracks/TrackSlope.h"

#include <QThreadPool>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

TrackSlopeDisplay::TrackSlopeDisplay()
{
    QObject::connect(&m_worker, &QFutureWatcherBase::finished, &m_worker, [this] {
        m_running = false;
        if (m_workerGeneration == m_generation && m_cancel
            && !m_cancel->load(std::memory_order_relaxed)) {
            m_results = m_worker.result();
            const auto notify = publish;
            notify();
        } else {
            start();
        }
    });
}

TrackSlopeDisplay::~TrackSlopeDisplay()
{
    if (m_cancel)
        m_cancel->store(true, std::memory_order_relaxed);
}

void TrackSlopeDisplay::refresh()
{
    ++m_generation;
    if (m_cancel)
        m_cancel->store(true, std::memory_order_relaxed);
    m_results.clear();
    if (!m_running)
        start();
}

void TrackSlopeDisplay::start()
{
    const auto requests = inputs();
    if (requests.isEmpty())
        return;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_cancel;
    const auto hook = testHook;
    m_workerGeneration = m_generation;
    m_running = true;
    static auto *pool = [] { auto *p = new QThreadPool; p->setMaxThreadCount(2); return p; }();
    m_worker.setFuture(QtConcurrent::run(pool, [requests, cancel, hook] {
        if (hook)
            hook();
        Series result;
        for (auto it = requests.cbegin(); it != requests.cend(); ++it) {
            QList<QPointF> points;
            QList<double> elevations;
            for (const auto &input : it.value()) {
                if (cancel->load(std::memory_order_relaxed) || input.first.size() != input.second.size())
                    return Series{};
                points.append(input.first);
                elevations.append(input.second);
            }
            const auto slopes = TrackSlope::calculate(points, elevations, *cancel);
            if (!slopes) {
                if (cancel->load(std::memory_order_relaxed))
                    return Series{};
                continue; // An over-budget track falls back to its solid color.
            }
            TrackSlopes series;
            double minimum = 0;
            double maximum = 0;
            for (const double slope : *slopes) {
                if (cancel->load(std::memory_order_relaxed))
                    return Series{};
                if (std::isfinite(slope)) {
                    minimum = std::min(minimum, slope);
                    maximum = std::max(maximum, slope);
                }
            }
            // Each side of the relative palette is scaled independently, with zero fixed.
            series.downhillScale = minimum < 0 ? -minimum : std::max(maximum, 1.0);
            series.uphillScale = maximum > 0 ? maximum : std::max(-minimum, 1.0);
            qsizetype offset = 0;
            for (const auto &input : it.value()) {
                series.segments.append(slopes->mid(offset, input.first.size()));
                offset += input.first.size();
            }
            result.insert(it.key(), series);
        }
        return result;
    }));
}
