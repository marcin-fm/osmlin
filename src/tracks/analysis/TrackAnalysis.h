#pragma once

#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "tracks/analysis/TrackIntervals.h"

#include <QDateTime>
#include <QGeoCoordinate>
#include <QVariantMap>

#include <algorithm>
#include <limits>

class TrackAnalysis {
public:
    using Sample = TrackIntervals::Sample;

    QList<QGeoCoordinate> coordinates;
    QList<QList<Sample>> sections;
    QList<Sample> elevationSection;
    double expectedSeconds = 0;
    bool collectSamples = false;
    bool chartIncludeSectionGaps = false;

    void finishElevationSection();
    void startSection();
    void add(const OsmAnd::GpxDocument::WptPt &point, const QPointF &previous);
    QVariantMap chart() const;
    QVariantMap summary(bool withoutGaps) const;

private:
    struct Statistics {
        double sum = 0;
        double maximum = 0;
        qsizetype count = 0;

        void add(double value)
        {
            sum += value;
            maximum = count ? std::max(maximum, value) : value;
            ++count;
        }

        double mean(double fallback = -1) const { return count ? sum / count : fallback; }
    };

    double distance = 0;
    double elapsed = 0;
    qint64 chartMillis = 0;
    bool completeChartTimes = true;
    bool chartMissingAtEnd = false;
    bool chartTimeAfterMissing = false;
    QDateTime previousChartTime;
    qint64 completedSectionMillis = 0;
    double minElevation = std::numeric_limits<double>::infinity();
    double maxElevation = -std::numeric_limits<double>::infinity();
    double movingDistance = 0;
    qint64 movingMillis = 0;
    double elevationGain = 0;
    double elevationLoss = 0;
    Statistics elevation, trackSpeed, sensorSpeed, heartRate, cadence, power, temperature, filterTemperature;
    QDateTime firstTime;
    QDateTime lastTime;
    QDateTime firstSectionTime;
    QDateTime lastSectionTime;
    QDateTime previousTime;
    bool hasRecordedSpeed = false;
    bool hasSpeed = false;
    bool hasVehicleMetrics = false;

    void addSensors(const OsmAnd::GpxDocument::WptPt &point);
    double duration(bool withoutGaps) const;
};
