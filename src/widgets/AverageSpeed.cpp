#include "AverageSpeed.h"
#include "settings/UnitFormatter.h"

#include <QDateTime>
#include <cmath>

void AverageSpeed::addFix(const QGeoPositionInfo &fix, qint64 now)
{
    if (!fix.isValid() || !fix.hasAttribute(QGeoPositionInfo::GroundSpeed))
        return;
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    if (!std::isfinite(speed) || speed < 0)
        return;
    while (!m_samples.empty() && m_samples.front().time < now - 3600000)
        m_samples.pop_front();
    m_samples.push_back({now, speed});
    emit changed();
}

double AverageSpeed::average(qint64 now, qint64 interval, bool skipStops, double threshold, qint64 start) const
{
    double sum = 0;
    int count = 0;
    for (const auto &sample : m_samples) {
        if (sample.time >= start && sample.time <= now && now - sample.time <= interval
            && (!skipStops || sample.speed >= threshold)) {
            sum += sample.speed;
            ++count;
        }
    }
    return count ? sum / count : std::numeric_limits<double>::quiet_NaN();
}

double AverageSpeed::value() const
{
    double threshold = 1.0 / 3.6;
    if (m_unit == UnitFormatter::MetersPerSecond)
        threshold = 1;
    else if (m_unit == UnitFormatter::MilesPerHour || m_unit == UnitFormatter::MinutesPerMile)
        threshold = 1609.344 / 3600;
    else if (m_unit == UnitFormatter::Knots)
        threshold = 1852.0 / 3600;
    return average(QDateTime::currentMSecsSinceEpoch(), qint64(m_interval) * 1000, m_skipStops, threshold, m_start);
}

void AverageSpeed::configure(int intervalSeconds, bool skipStops, int speedUnit)
{
    m_interval = intervalSeconds;
    m_skipStops = skipStops;
    m_unit = speedUnit;
    emit changed();
}

void AverageSpeed::reset()
{
    m_start = QDateTime::currentMSecsSinceEpoch() + 1;
    emit changed();
}

void AverageSpeed::refresh() { emit changed(); }
