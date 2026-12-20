#pragma once

#include <QElapsedTimer>
#include <QtGlobal>

class RouteCalculationScheduler;

// Owns the location-driven retry and its relationship with the shared scheduler.
// Route installation and signals remain with RoutePlanner.
class RerouteLifecycle
{
public:
    struct Completion {
        bool obsolete;
        qsizetype requestedStops;
        quint64 calculationGeneration;
    };

    bool active() const { return m_active; }
    bool begin(bool estimated, bool offRoute, bool offRouteEnabled,
               bool wrongDirection, bool wrongDirectionEnabled, bool aircraft,
               const RouteCalculationScheduler &scheduler);
    void cancel(RouteCalculationScheduler &scheduler);
    void resetRetry();
    void captureRequest(qsizetype passedStops);
    qsizetype requestedStops() const { return m_requestedStops; }
    Completion complete(qsizetype passedStops, quint64 calculationGeneration);
    void againstMovement();
    bool mayReport(const Completion &completion, qsizetype passedStops,
                   quint64 calculationGeneration) const;

private:
    friend class MapViewTest;
    bool m_active = false;
    qsizetype m_requestedStops = 0;
    QElapsedTimer m_finished;
    int m_wait = 0;
};
