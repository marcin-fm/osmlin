#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QPointF>
#include <atomic>
#include <functional>
#include <memory>

class TrackSlopeDisplay
{
public:
    using Input = QPair<QList<QPointF>, QList<double>>;
    using Requests = QHash<QString, QList<Input>>;
    struct TrackSlopes {
        QList<QList<double>> segments;
        double downhillScale = 1;
        double uphillScale = 1;
    };
    using Series = QHash<QString, TrackSlopes>;

    TrackSlopeDisplay();
    ~TrackSlopeDisplay();
    void refresh();
    const Series &results() const { return m_results; }
    bool running() const { return m_running; }
    QFuture<Series> future() const { return m_worker.future(); }

    std::function<Requests()> inputs;
    std::function<void()> publish;
    std::function<void()> testHook;

private:
    void start();
    QFutureWatcher<Series> m_worker;
    std::shared_ptr<std::atomic_bool> m_cancel;
    Series m_results;
    quint64 m_generation = 0;
    quint64 m_workerGeneration = 0;
    bool m_running = false;
};
