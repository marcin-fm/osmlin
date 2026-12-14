#include "TrackChart.h"

#include <algorithm>
#include <cmath>

bool TrackChart::hasElevationsAtIncreasingDistances() const
{
    double firstElevationDistance = -1;
    for (const auto &section : sections) {
        for (const auto &sample : section) {
            if (!std::isfinite(sample.elevation))
                continue;
            if (firstElevationDistance < 0)
                firstElevationDistance = sample.distance;
            else if (sample.distance > firstElevationDistance)
                return true;
        }
    }
    return false;
}

void TrackChart::flushSection(QVariantList &values, QVariantList &sections)
{
    if (!values.isEmpty()) {
        sections.append(QVariant(values));
        values.clear();
    }
}

void TrackChart::prependSlopeEndpoint(QList<Sample> &input, const Sample &endpoint)
{
    auto first = input.first();
    first.distance = endpoint.distance;
    first.location = endpoint.location;
    input.prepend(first);
}

void TrackChart::appendSlopeEndpoint(QList<Sample> &input, const Sample &endpoint)
{
    const auto &a = input.at(input.size() - 2);
    const auto &b = input.last();
    auto last = endpoint;
    last.elevation = b.elevation + (b.elevation - a.elevation)
        * (last.distance - b.distance) / (b.distance - a.distance);
    input.append(last);
}

void TrackChart::appendSection(const QList<Sample> &section, bool generalTimedSlope,
                               SectionOutputs &outputs) const
{
    QVariantList elevations;
    QVariantList speeds;
    QList<Sample> slopeInput;
    for (const auto &sample : section) {
        QVariantMap value{
            {QStringLiteral("location"), sample.location},
            {QStringLiteral("distance"), sample.distance},
            {QStringLiteral("elapsed"), sample.elapsed}};
        if (sample.timestamp > 0)
            value.insert(QStringLiteral("timestamp"), sample.timestamp);
        // A missing point followed by a timed point has no reliable
        // time coordinate. Break the line there, but resume using
        // only known adjacent deltas rather than Android's epoch delta.
        if ((completeChartTimes || (sections.size() == 1 && !chartTimeAfterMissing)
             || (sample.timestamp > 0 && (chartTimeAfterMissing || sections.size() > 1)))
            && (sections.size() == 1 || chartIncludeSectionGaps) && firstTime.isValid())
            value.insert(QStringLiteral("timestamp"), firstTime.toMSecsSinceEpoch() + sample.chartMillis);
        if (std::isfinite(sample.elevation)) {
            value.insert(QStringLiteral("value"), sample.elevation);
            elevations.append(value);
            if (slopeInput.isEmpty() || slopeInput.last().distance != sample.distance)
                slopeInput.append(sample);
        } else {
            flushSection(elevations, outputs.elevations);
        }
        if (std::isfinite(sample.speed)) {
            value.insert(QStringLiteral("value"), sample.speed);
            speeds.append(value);
        } else {
            flushSection(speeds, outputs.speeds);
        }
    }
    flushSection(elevations, outputs.elevations);
    // Android's slope x-axis uses the analysis time span even if
    // some individual point timestamps are missing.
    const bool timedSlope = sections.size() == 1
        && firstTime.isValid() && lastTime.isValid();
    // GPXInterpolator starts at distance zero with the first
    // available elevation even when earlier elevations are absent.
    if (timedSlope && !slopeInput.isEmpty()
        && section.first().distance < slopeInput.first().distance)
        prependSlopeEndpoint(slopeInput, section.first());
    // Android extrapolates the last elevation pair through a
    // trailing elevation gap up to the track's total distance.
    if (timedSlope && slopeInput.size() >= 2
        && section.last().distance > slopeInput.last().distance)
        appendSlopeEndpoint(slopeInput, section.last());
    if (generalTimedSlope) {
        for (const auto &sample : slopeInput) {
            if (!outputs.generalSlopeInput.isEmpty() && outputs.generalSlopeInput.last().distance == sample.distance)
                outputs.generalSlopeInput.last() = sample;
            else
                outputs.generalSlopeInput.append(sample);
        }
    } else {
        const auto slopes = slopeChart(slopeInput, timedSlope ? firstTime.toMSecsSinceEpoch() : 0,
                                       timedSlope ? firstTime.msecsTo(lastTime) : 0);
        if (!slopes.isEmpty())
            outputs.slopes.append(QVariant(slopes));
    }
    flushSection(speeds, outputs.speeds);
}

void TrackChart::appendGeneralSlope(QList<Sample> &input, QVariantList &slopeSections) const
{
    const Sample *first = nullptr;
    const Sample *last = nullptr;
    for (const auto &section : sections) {
        if (section.isEmpty())
            continue;
        if (!first)
            first = &section.first();
        last = &section.last();
    }
    if (!first)
        return;
    if (input.first().distance > first->distance)
        prependSlopeEndpoint(input, *first);
    if (input.last().distance < last->distance)
        appendSlopeEndpoint(input, *last);
    const auto slopes = slopeChart(input, firstTime.toMSecsSinceEpoch(),
                                   firstTime.msecsTo(lastTime));
    if (!slopes.isEmpty())
        slopeSections.append(QVariant(slopes));
}

QVariantMap TrackChart::build() const
{
    SectionOutputs outputs;
    const bool generalTimedSlope = sections.size() > 1
        && chartIncludeSectionGaps && firstTime.isValid() && lastTime.isValid()
        && hasElevationsAtIncreasingDistances();
    for (const auto &section : sections)
        appendSection(section, generalTimedSlope, outputs);
    if (generalTimedSlope)
        appendGeneralSlope(outputs.generalSlopeInput, outputs.slopes);
    return {
        {QStringLiteral("distance"), distance},
        {QStringLiteral("elapsed"), elapsed},
        {QStringLiteral("slopeTimeSpan"), firstTime.isValid() && lastTime.isValid()
             ? firstTime.msecsTo(lastTime) / 1000.0 : 0},
        {QStringLiteral("startTimestamp"), firstTime.isValid() ? firstTime.toMSecsSinceEpoch() : 0},
        {QStringLiteral("endTimestamp"), (sections.size() == 1 || chartIncludeSectionGaps) && firstTime.isValid()
             ? firstTime.toMSecsSinceEpoch() + chartMillis : lastTime.isValid() ? lastTime.toMSecsSinceEpoch() : 0},
        {QStringLiteral("elevation"), outputs.elevations},
        {QStringLiteral("slope"), outputs.slopes},
        {QStringLiteral("speed"), hasSpeed ? outputs.speeds : QVariantList{}}};
}

QVariantList TrackChart::slopeChart(const QList<Sample> &input, qint64 origin, qint64 span)
{
    if (input.size() < 2)
        return {};
    const double start = input.first().distance;
    const double extent = input.last().distance - start;
    // ChartUtils interpolates every five meters and differentiates using a 20 m window.
    // Bound the number of interpolated samples on long GPX files.
    const double step = std::max(5.0, extent / 10000);
    const int count = int(extent / step) + 1;
    if (count < 5)
        return {};

    QList<double> elevations;
    QList<double> times;
    QList<qint64> timestamps;
    QList<const Sample *> nearest;
    elevations.reserve(count);
    times.reserve(count);
    timestamps.reserve(count);
    nearest.reserve(count);
    qsizetype right = 1;
    for (int index = 0; index < count; ++index) {
        const double distance = start + step * index;
        while (right + 1 < input.size() && input.at(right).distance < distance)
            ++right;
        const auto &a = input.at(right - 1);
        const auto &b = input.at(right);
        const double fraction = (distance - a.distance) / (b.distance - a.distance);
        elevations.append(a.elevation + (b.elevation - a.elevation) * fraction);
        times.append(a.elapsed + (b.elapsed - a.elapsed) * fraction);
        // A missing or decreasing clock cannot support interpolation, but
        // an exact endpoint still has its own known time.
        timestamps.append(fraction == 0 ? a.timestamp
                          : fraction == 1 ? b.timestamp
                          : a.timestamp > 0 && b.timestamp >= a.timestamp
                                ? a.timestamp + qint64((b.timestamp - a.timestamp) * fraction) : 0);
        nearest.append(fraction < 0.5 ? &a : &b);
    }

    QVariantList result;
    result.reserve(count);
    for (int index = 0; index < count; ++index) {
        const double h = elevations.at(index);
        double rise = 0;
        if (index < 2)
            rise = -1.5 * h + 2 * elevations.at(index + 1) - 0.5 * elevations.at(index + 2);
        else if (index >= count - 2)
            rise = 0.5 * elevations.at(index - 2) - 2 * elevations.at(index - 1) + 1.5 * h;
        else
            rise = (elevations.at(index + 2) - elevations.at(index - 2)) / 4;
        QVariantMap sample{
            {QStringLiteral("location"), nearest.at(index)->location},
            {QStringLiteral("distance"), start + step * index},
            {QStringLiteral("elapsed"), origin > 0 ? double(span) * index / count / 1000.0 : times.at(index)},
            {QStringLiteral("value"), 100 * rise / step}};
        if (origin > 0)
            sample.insert(QStringLiteral("timestamp"), origin + qint64(double(span) * index / count));
        else if (timestamps.at(index) > 0)
            sample.insert(QStringLiteral("timestamp"), timestamps.at(index));
        result.append(sample);
    }
    return result;
}
