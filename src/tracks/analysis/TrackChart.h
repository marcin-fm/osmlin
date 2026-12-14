#pragma once

#include "TrackIntervals.h"

#include <QDateTime>

// The sections are borrowed and must outlive the synchronous build() call.
struct TrackChart {
    explicit TrackChart(const QList<QList<TrackIntervals::Sample>> &sections) : sections(sections) {}

    double distance = 0;
    double elapsed = 0;
    qint64 chartMillis = 0;
    QDateTime firstTime;
    QDateTime lastTime;
    bool completeChartTimes = true;
    bool chartTimeAfterMissing = false;
    bool chartIncludeSectionGaps = false;
    bool hasSpeed = false;

    QVariantMap build() const;

private:
    using Sample = TrackIntervals::Sample;
    struct SectionOutputs {
        QVariantList elevations;
        QVariantList slopes;
        QVariantList speeds;
        QList<Sample> generalSlopeInput;
    };
    const QList<QList<Sample>> &sections;
    bool hasElevationsAtIncreasingDistances() const;
    void appendSection(const QList<Sample> &section, bool generalTimedSlope,
                       SectionOutputs &outputs) const;
    void appendGeneralSlope(QList<Sample> &input, QVariantList &slopeSections) const;
    static void flushSection(QVariantList &values, QVariantList &sections);
    static void prependSlopeEndpoint(QList<Sample> &input, const Sample &endpoint);
    static void appendSlopeEndpoint(QList<Sample> &input, const Sample &endpoint);
    static QVariantList slopeChart(const QList<Sample> &input, qint64 origin, qint64 span);
};
