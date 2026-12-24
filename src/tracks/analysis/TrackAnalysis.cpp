#include <OsmAndCore/QtExtensions.h>

#include "TrackAnalysis.h"
#include "tracks/analysis/TrackChart.h"
#include "tracks/analysis/ElevationAnalysis.h"

#include <GeographicLib/Geodesic.hpp>

#include <cmath>
#include <limits>

using Gpx = OsmAnd::GpxDocument;

void TrackAnalysis::finishElevationSection()
{
    const auto [gain, loss] = ElevationAnalysis::differences(elevationSection);
    elevationGain += gain;
    elevationLoss += loss;
    elevationSection.clear();
}

void TrackAnalysis::startSection()
{
    finishElevationSection();
    completedSectionMillis += firstSectionTime.msecsTo(lastSectionTime);
    firstSectionTime = {};
    lastSectionTime = {};
    previousTime = {};
    if (collectSamples && (sections.isEmpty() || !sections.last().isEmpty()))
        sections.append(QList<Sample>{});
}

void TrackAnalysis::addSensors(const Gpx::WptPt &point)
{
    if (point.extensions.isEmpty())
        return;
    const auto values = point.getValues();
    const auto read = [&values](const QStringList &names) {
        for (const auto &name : names) {
            for (const auto &key : {name, QStringLiteral("TrackPointExtension:") + name}) {
                bool ok = false;
                const double value = values.value(key).toDouble(&ok);
                if (ok && std::isfinite(value))
                    return value;
            }
        }
        return std::numeric_limits<double>::quiet_NaN();
    };
    const auto addPositive = [](Statistics &statistics, double value) {
        if (value > 0)
            statistics.add(value);
    };
    addPositive(sensorSpeed, read({QStringLiteral("speed_sensor")}));
    addPositive(heartRate, read({QStringLiteral("hr"), QStringLiteral("heartrate")}));
    addPositive(cadence, read({QStringLiteral("cad"), QStringLiteral("cadence")}));
    addPositive(power, read({QStringLiteral("power")}));
    for (const auto *key : {"vm_eload", "vm_tpos", "vm_eotemp", "vm_fpress", "vm_bvol",
                            "vm_atemp", "vm_espeed", "vm_runtime", "vm_vspeed", "vm_itemp",
                            "vm_ctemp", "vm_fcons", "vm_fuel"}) {
        if (read({QString::fromLatin1(key)}) > 0) {
            hasVehicleMetrics = true;
            break;
        }
    }
    const auto air = read({QStringLiteral("atemp")});
    const auto water = read({QStringLiteral("wtemp"), QStringLiteral("temp")});
    const auto value = std::isfinite(air) ? (std::isfinite(water) ? std::max(air, water) : air) : water;
    if (std::isfinite(value)) {
        temperature.add(value);
        // GpxTrackAnalysis aggregates only positive sensor temperatures for filters.
        if (value > 0)
            filterTemperature.add(value);
    }
}

void TrackAnalysis::add(const Gpx::WptPt &point, const QPointF &previous)
{
    const auto &position = point.position;
    coordinates.append({position.latitude, position.longitude});
    double length = 0;
    if (std::isfinite(previous.x())) {
        GeographicLib::Geodesic::WGS84().Inverse(previous.y(), previous.x(),
                                                  position.latitude, position.longitude, length);
        distance += length;
    }
    if (std::isfinite(point.elevation)) {
        minElevation = std::min(minElevation, point.elevation);
        maxElevation = std::max(maxElevation, point.elevation);
        elevation.add(point.elevation);
    }
    if (point.timestamp.isValid()) {
        if (!firstTime.isValid() || point.timestamp < firstTime)
            firstTime = point.timestamp;
        if (!lastTime.isValid() || point.timestamp > lastTime)
            lastTime = point.timestamp;
        if (!firstSectionTime.isValid() || point.timestamp < firstSectionTime)
            firstSectionTime = point.timestamp;
        if (!lastSectionTime.isValid() || point.timestamp > lastSectionTime)
            lastSectionTime = point.timestamp;
    }
    const bool timeSpecified = previousTime.isValid() && point.timestamp.isValid();
    const qint64 intervalMillis = timeSpecified ? std::max(qint64(0), previousTime.msecsTo(point.timestamp)) : 0;
    // Android accumulates nonnegative point deltas from the earliest time.
    // Android stores missing times as zero: a trailing missing point adds
    // max(0, 0 - previousTime), i.e. no elapsed time. A later timed point
    // needs separate handling because its delta is measured from zero.
    if (!point.timestamp.isValid() || point.timestamp.toMSecsSinceEpoch() <= 0) {
        completeChartTimes = false;
        chartMissingAtEnd = true;
    } else if (chartMissingAtEnd) {
        chartTimeAfterMissing = true;
    }
    if (previousTime.isValid())
        chartMillis += intervalMillis;
    else if (chartIncludeSectionGaps && previousChartTime.isValid() && point.timestamp.isValid())
        chartMillis += std::max(qint64(0), previousChartTime.msecsTo(point.timestamp));
    previousChartTime = point.timestamp;
    const double interval = intervalMillis / 1000.0;
    elapsed += interval;
    double speed = qQNaN();
    if (std::isfinite(point.speed) && point.speed > 0) {
        speed = point.speed;
        hasRecordedSpeed = true;
    } else if (!hasRecordedSpeed && interval > 0) {
        speed = length / interval;
    }
    if (std::isfinite(speed) && speed > 0) {
        hasSpeed = true;
        trackSpeed.add(speed);
        if (timeSpecified && length > intervalMillis / 10000.0) {
            movingDistance += length;
            movingMillis += intervalMillis;
        }
    }
    addSensors(point);
    const Sample sample{{position.longitude, position.latitude}, distance, elapsed,
                        point.elevation, speed,
                        timeSpecified ? std::abs(previousTime.msecsTo(point.timestamp) / 1000) : 0,
                        point.timestamp.isValid() ? point.timestamp.toMSecsSinceEpoch() : 0,
                        chartMillis};
    elevationSection.append(sample);
    if (collectSamples)
        sections.last().append(sample);
    previousTime = point.timestamp;
}

double TrackAnalysis::duration(bool withoutGaps) const
{
    const auto milliseconds = withoutGaps
        ? completedSectionMillis + firstSectionTime.msecsTo(lastSectionTime)
        : firstTime.msecsTo(lastTime);
    return milliseconds > 0 ? milliseconds / 1000.0 : expectedSeconds;
}

QVariantMap TrackAnalysis::chart() const
{
    TrackChart chart(sections);
    chart.distance = distance;
    chart.elapsed = elapsed;
    chart.chartMillis = chartMillis;
    chart.firstTime = firstTime;
    chart.lastTime = lastTime;
    chart.completeChartTimes = completeChartTimes;
    chart.chartTimeAfterMissing = chartTimeAfterMissing;
    chart.chartIncludeSectionGaps = chartIncludeSectionGaps;
    chart.hasSpeed = hasSpeed;
    return chart.build();
}

QVariantMap TrackAnalysis::summary(bool withoutGaps) const
{
    return {
        {QStringLiteral("distance"), distance},
        {QStringLiteral("duration"), duration(withoutGaps)},
        {QStringLiteral("filterDuration"), firstTime.isValid() && lastTime.isValid()
             ? std::max(qint64(0), firstTime.msecsTo(lastTime)) / 1000.0 : 0.0},
        {QStringLiteral("points"), coordinates.size()},
        {QStringLiteral("hasElevation"), std::isfinite(minElevation)},
        {QStringLiteral("hasSpeed"), hasSpeed},
        {QStringLiteral("hasCharts"), std::isfinite(minElevation) || hasSpeed},
        {QStringLiteral("minElevation"), minElevation},
        {QStringLiteral("maxElevation"), maxElevation},
        {QStringLiteral("avgElevation"), elevation.mean(0)},
        {QStringLiteral("elevationGain"), elevationGain},
        {QStringLiteral("elevationLoss"), elevationLoss},
        {QStringLiteral("movingMillis"), movingMillis},
        {QStringLiteral("maxSpeed"), trackSpeed.maximum},
        {QStringLiteral("avgSpeed"), movingMillis > 0
            ? 1000 * movingDistance / movingMillis : trackSpeed.mean()},
        {QStringLiteral("maxSensorSpeed"), sensorSpeed.maximum},
        {QStringLiteral("avgSensorSpeed"), sensorSpeed.mean()},
        {QStringLiteral("maxHeartRate"), std::trunc(heartRate.maximum)},
        {QStringLiteral("avgHeartRate"), heartRate.mean()},
        {QStringLiteral("maxCadence"), cadence.maximum},
        {QStringLiteral("avgCadence"), cadence.mean()},
        {QStringLiteral("maxPower"), std::trunc(power.maximum)},
        {QStringLiteral("avgPower"), power.mean()},
        {QStringLiteral("maxTemperature"), std::trunc(temperature.maximum)},
        {QStringLiteral("avgTemperature"), temperature.mean()},
        {QStringLiteral("hasTemperature"), temperature.count > 0},
        {QStringLiteral("filterAvgTemperature"), filterTemperature.mean()},
        {QStringLiteral("filterMaxTemperature"), std::trunc(filterTemperature.maximum)},
        {QStringLiteral("hasVehicleMetrics"), hasVehicleMetrics}};
}
