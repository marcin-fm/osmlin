#pragma once

#include "tracks/analysis/ElevationAnalysis.h"

#include <QGeoPositionInfo>
#include <optional>

// Derived live recording statistics. Replaying stored fixes through append()
// reconstructs the same state after an interruption.
class RecordingMetrics
{
public:
    struct CyclingSample {
        std::optional<double> speed;
        std::optional<double> cadence;
        std::optional<double> distance;
    };
    struct RecordedFix {
        QGeoPositionInfo position;
        std::optional<int> heartRate;
        CyclingSample cycling;
    };

    void append(const QGeoPositionInfo &fix, std::optional<int> heartRate,
                const CyclingSample &cycling, bool newSegment);
    void clear();
    double tripAverageSpeed() const;

    const QList<QList<RecordedFix>> &segments() const { return m_segments; }
    int pointCount() const { return m_pointCount; }
    double distance() const { return m_distance; }
    double duration() const { return m_durationMs / 1000.0; }
    double maximumSpeed() const { return m_maximumSpeed; }
    double movingTime() const { return m_movingTimeMs / 1000.0; }
    double ascent() const { return m_ascent; }
    double descent() const { return m_descent; }
    const ElevationAnalysis::Slope &uphill() const { return m_lastUphillSlope; }
    const ElevationAnalysis::Slope &downhill() const { return m_lastDownhillSlope; }

private:
    struct ElevationSample {
        QPointF location;
        double elevation;
    };

    QList<QList<RecordedFix>> m_segments;
    int m_pointCount = 0;
    double m_distance = 0;
    double m_maximumSpeed = 0;
    double m_ascent = 0;
    double m_descent = 0;
    double m_completedAscent = 0;
    double m_completedDescent = 0;
    QList<ElevationSample> m_elevationSection;
    ElevationAnalysis::Slope m_lastUphillSlope;
    ElevationAnalysis::Slope m_lastDownhillSlope;
    qint64 m_durationMs = 0;
    qint64 m_movingTimeMs = 0;
    bool m_hasRecordedSpeed = false;
};
