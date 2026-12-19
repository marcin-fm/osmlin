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

    void request(const Factory &factory);
    // Reroute starts only after the planner's busy check and leaves a pending
    // replacement untouched, as a reentrant completion can already have one.
    void start(const Factory &factory);
    void discardCurrent() { m_discard = true; }
    void cancelPendingAndDiscard() { m_discard = true; m_pending = false; }
    bool busy() const { return m_busy; }
    quint64 generation() const { return m_generation; }
    void waitForFinished() { m_worker.waitForFinished(); }

signals:
    void replacementRequested();
    void resultReady(const RouteProvider::Route &route);

private:
    friend class MapViewTest;
    QFutureWatcher<RouteProvider::Route> m_worker;
    bool m_busy = false;
    bool m_pending = false;
    bool m_discard = false;
    quint64 m_generation = 0;
};
