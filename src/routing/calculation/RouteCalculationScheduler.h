#pragma once

#include "routing/RouteProvider.h"

#include <QFutureWatcher>
#include <QObject>
#include <functional>

// Serializes route calculations without retaining a snapshot of a replacement.
class RouteCalculationScheduler : public QObject
{
    Q_OBJECT
public:
    using Factory = std::function<QFuture<RouteProvider::Route>()>;

    explicit RouteCalculationScheduler(QObject *parent = nullptr);
    ~RouteCalculationScheduler() override;

    void discardCurrent()
    {
        if (m_completion != Completion::Replace)
            m_completion = Completion::Discard;
    }
    void cancelPendingAndDiscard() { m_completion = Completion::Discard; }
    bool busy() const { return m_busy; }
    quint64 generation() const { return m_generation; }
    void waitForFinished() { m_worker.waitForFinished(); }

signals:
    void replacementRequested();
    void resultReady(const RouteProvider::Route &route);

private:
    friend class CalculationLifecycle;
    friend class MapViewTest;
    void replaceWhenFinished() { m_completion = Completion::Replace; }
    void publish() { m_completion = Completion::Publish; }
    void start(const Factory &factory);
    QFutureWatcher<RouteProvider::Route> m_worker;
    bool m_busy = false;
    enum class Completion { Publish, Discard, Replace };
    Completion m_completion = Completion::Publish;
    quint64 m_generation = 0;
};
