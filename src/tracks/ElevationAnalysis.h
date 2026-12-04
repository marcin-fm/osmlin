#pragma once

#include <QList>
#include <QPointF>
#include <algorithm>
#include <cmath>
#include <utility>

// Sample provides location (longitude, latitude) and elevation.
namespace ElevationAnalysis {
double distance(const QPointF &a, const QPointF &b);
template<typename Sample>
QList<qsizetype> extrema(const QList<Sample> &section, QList<qsizetype> *surviving = nullptr)
{
    if (surviving)
        surviving->clear();
    if (section.size() < 4)
        return {};
    // Android's ElevationApproximator discards reversals and grades over 70%.
    QList<qsizetype> candidates;
    qsizetype previous = 0;
    for (qsizetype i = 1; i < section.size() - 1; ++i) {
        const double elevation = section.at(i).elevation;
        if ((elevation - section.at(previous).elevation) * (section.at(i + 1).elevation - elevation) > 0) {
            candidates.append(i);
            previous = i;
        }
    }
    const auto directDistance = [&section](qsizetype first, qsizetype last) {
        const auto &a = section.at(first).location;
        const auto &b = section.at(last).location;
        return distance(a, b);
    };
    QList<qsizetype> survivors;
    previous = 0;
    for (const auto i : candidates) {
        const double change = section.at(i).elevation - section.at(previous).elevation;
        if (std::abs(change * 100 / directDistance(previous, i)) > 70.0)
            continue;
        survivors.append(i);
        previous = i;
    }
    if (survivors.size() < 2)
        return {};
    if (std::isfinite(section.first().elevation))
        survivors.prepend(0);
    if (std::isfinite(section.last().elevation))
        survivors.append(section.size() - 1);
    if (surviving)
        *surviving = survivors;
    // ElevationDiffsCalculator retains points more than 7 m from each chord.
    QList<QPointF> profile;
    profile.reserve(survivors.size());
    previous = 0;
    for (const auto i : survivors) {
        profile.append({previous == 0 ? 0.0 : directDistance(previous, i), section.at(i).elevation});
        previous = i;
    }
    const auto last = profile.size() - 1;
    QList<bool> selected(profile.size(), false);
    selected[0] = selected[last] = true;
    QList<QPair<qsizetype, qsizetype>> pending{{0, last}};
    while (!pending.isEmpty()) {
        const auto [start, end] = pending.takeLast();
        const auto chord = profile.at(end) - profile.at(start);
        const double chordSquared = QPointF::dotProduct(chord, chord);
        double maximum = 7 * 7;
        qsizetype farthest = start;
        for (qsizetype i = start + 1; i < end; ++i) {
            const auto relative = profile.at(i) - profile.at(start);
            const double factor = chordSquared == 0 ? 0
                : std::clamp(QPointF::dotProduct(relative, chord) / chordSquared, 0.0, 1.0);
            const auto offset = relative - factor * chord;
            const double squared = QPointF::dotProduct(offset, offset);
            if (squared > maximum) {
                maximum = squared;
                farthest = i;
            }
        }
        if (farthest != start) {
            selected[farthest] = true;
            pending.append({start, farthest});
            pending.append({farthest, end});
        }
    }
    QList<qsizetype> result;
    for (qsizetype i = 0; i < survivors.size(); ++i)
        if (selected.at(i))
            result.append(survivors.at(i));
    return result;
}

struct Slope {
    double elevation = 0;
    double distance = 0;
    bool valid = false;
    qsizetype start = 0;
    qsizetype end = 0;
    qint64 movingTimeMs = 0;
    double maxSpeed = 0;
    double averageSpeed() const { return movingTimeMs > 0 ? distance * 1000 / movingTimeMs : 0; }
    int percent() const { return valid && distance > 0 ? int(elevation * 100 / distance) : 0; }
};

template<typename Sample>
std::pair<Slope, Slope> lastSlopes(const QList<Sample> &section)
{
    QList<qsizetype> survivors;
    const auto indexes = extrema(section, &survivors);
    Slope uphill, downhill, current;
    int direction = 0;
    for (qsizetype i = 1; i < indexes.size(); ++i) {
        const auto first = indexes.at(i - 1), last = indexes.at(i);
        const double change = section.at(last).elevation - section.at(first).elevation;
        const int next = change > 0 ? 1 : change < 0 ? -1 : 0;
        if (!next)
            continue;
        double distance = 0;
        for (qsizetype j = 1; j < survivors.size(); ++j) {
            if (survivors.at(j) <= first || survivors.at(j) > last)
                continue;
            const auto previous = survivors.at(j - 1);
            if (previous == 0)
                continue;
            const auto &a = section.at(previous).location;
            const auto &b = section.at(survivors.at(j)).location;
            distance += ElevationAnalysis::distance(a, b);
        }
        if (next != direction) {
            current = {};
            current.start = first;
        }
        current.valid = true;
        current.end = last;
        current.elevation += std::abs(change);
        current.distance += distance;
        (next > 0 ? uphill : downhill) = current;
        direction = next;
    }
    return {uphill, downhill};
}

template<typename Sample>
std::pair<double, double> differences(const QList<Sample> &section)
{
    double gain = 0, loss = 0;
    const auto indexes = extrema(section);
    for (qsizetype i = 1; i < indexes.size(); ++i) {
        const double change = section.at(indexes.at(i)).elevation
            - section.at(indexes.at(i - 1)).elevation;
        gain += std::max(change, 0.0);
        loss += std::max(-change, 0.0);
    }
    return {gain, loss};
}
}
