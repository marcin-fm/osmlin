#include "RecordingMetrics.h"

#include <algorithm>
#include <cmath>

double RecordingMetrics::tripAverageSpeed() const
{
    if (m_segments.isEmpty())
        return 0;
    const auto elapsed = m_segments.first().first().position.timestamp().msecsTo(
        m_segments.last().last().position.timestamp());
    return elapsed > 0 ? m_distance * 1000 / elapsed : 0;
}

void RecordingMetrics::append(const QGeoPositionInfo &fix, std::optional<int> heartRate,
                              const CyclingSample &cycling, bool newSegment)
{
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    if (std::isfinite(speed) && speed > 0)
        m_maximumSpeed = std::max(m_maximumSpeed, speed);
    if (std::isfinite(speed) && speed > 0)
        m_hasRecordedSpeed = true;
    if (newSegment) {
        const auto [gain, loss] = ElevationAnalysis::differences(m_elevationSection);
        m_completedAscent += gain;
        m_completedDescent += loss;
        m_elevationSection.clear();
        m_segments.append(QList<RecordedFix>());
    } else {
        const auto &last = m_segments.constLast().constLast().position;
        const auto distance = last.coordinate().distanceTo(fix.coordinate());
        const auto elapsed = last.timestamp().msecsTo(fix.timestamp());
        m_distance += distance;
        m_durationMs += elapsed;
        const bool movingSpeed = (std::isfinite(speed) && speed > 0)
            || (!m_hasRecordedSpeed && (!std::isfinite(speed) || speed == 0) && elapsed > 0 && distance > 0);
        if (movingSpeed && elapsed > 0 && distance > elapsed / 10000.0)
            m_movingTimeMs += elapsed;
    }
    m_segments.last().append({fix, heartRate, cycling});
    const auto coordinate = fix.coordinate();
    const double altitude = coordinate.altitude();
    m_elevationSection.append({{coordinate.longitude(), coordinate.latitude()},
                               std::isfinite(altitude) ? altitude : qQNaN()});
    const auto [gain, loss] = ElevationAnalysis::differences(m_elevationSection);
    m_ascent = std::max(m_ascent, m_completedAscent + gain);
    m_descent = std::max(m_descent, m_completedDescent + loss);
    const auto [uphill, downhill] = ElevationAnalysis::lastSlopes(m_elevationSection);
    const auto updateSlope = [this](ElevationAnalysis::Slope &old, ElevationAnalysis::Slope value) {
        if (!value.valid)
            return;
        const auto &fixes = m_segments.constLast();
        bool hasRecordedSpeed = false;
        for (const auto &segment : m_segments) {
            for (qsizetype i = 0; i < segment.size(); ++i) {
                const auto &position = segment.at(i).position;
                double speed = position.attribute(QGeoPositionInfo::GroundSpeed);
                if (!std::isfinite(speed) || speed < 0)
                    speed = 0;
                if (speed > 0)
                    hasRecordedSpeed = true;
                else if (!hasRecordedSpeed && i > 0) {
                    const auto &previous = segment.at(i - 1).position;
                    const auto elapsed = previous.timestamp().msecsTo(position.timestamp());
                    if (elapsed > 0)
                        speed = previous.coordinate().distanceTo(position.coordinate()) * 1000 / elapsed;
                }
                if (&segment == &fixes && i >= value.start && i <= value.end)
                    value.maxSpeed = std::max(value.maxSpeed, speed);
            }
        }
        for (auto i = value.start + 1; i <= value.end; ++i) {
            const auto &previous = fixes.at(i - 1).position;
            const auto &current = fixes.at(i).position;
            const qint64 elapsed = std::max(qint64(0), previous.timestamp().msecsTo(current.timestamp()));
            const auto seconds = elapsed / 1000;
            if (seconds <= 0)
                continue;
            const double distance = previous.coordinate().distanceTo(current.coordinate());
            double speed = current.attribute(QGeoPositionInfo::GroundSpeed);
            if (!std::isfinite(speed) || speed == 0)
                speed = distance / seconds;
            if (speed > 0 && distance > elapsed / 10000.0)
                value.movingTimeMs += elapsed;
        }
        value.start += m_pointCount - m_elevationSection.size() + 1;
        if (!old.valid || value.start > old.start)
            old = value;
        else if (value.start == old.start) {
            old.elevation = std::max(old.elevation, value.elevation);
            old.distance = std::max(old.distance, value.distance);
            old.movingTimeMs = std::max(old.movingTimeMs, value.movingTimeMs);
            old.maxSpeed = std::max(old.maxSpeed, value.maxSpeed);
        }
    };
    updateSlope(m_lastUphillSlope, uphill);
    updateSlope(m_lastDownhillSlope, downhill);
    ++m_pointCount;
}

void RecordingMetrics::clear()
{
    *this = RecordingMetrics{};
}
