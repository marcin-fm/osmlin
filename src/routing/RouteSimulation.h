#pragma once

#include <QGeoPositionInfo>
#include <QList>
#include <QPointF>

// Preview mode in Android's LocationSimulationThread.
class RouteSimulation
{
public:
    enum Mode { FastPreview, FixedSpeed, Realistic };
    static constexpr int intervalMs = 1500;
    static constexpr int minimumSpeedKmh = 5;
    static constexpr int maximumSpeedKmh = 900;

    struct TimedGpxFix {
        QGeoPositionInfo fix;
        int intervalMs;
    };

    static TimedGpxFix prepareTimedGpxFix(QGeoPositionInfo fix, const QGeoPositionInfo *previous,
                                          const QGeoPositionInfo *next, double speedup);

    void start(const QList<QPointF> &points, Mode mode = FastPreview,
               int speedKmh = minimumSpeedKmh, const QList<double> &edgeSpeeds = {},
               const QList<qsizetype> &trafficLights = {});
    QGeoPositionInfo next(const QDateTime &time);
    bool reachedSecondPoint() const { return m_reachedSecondPoint; }

private:
    QList<QPointF> m_points;
    QList<double> m_edgeSpeeds;
    QList<qsizetype> m_trafficLights;
    Mode m_mode = FastPreview;
    double m_fixedStep = 0;
    qsizetype m_nextPoint = 0;
    QGeoCoordinate m_current;
    bool m_reachedSecondPoint = false;
    double m_step = 0;
    int m_stopDelay = 0;
};
