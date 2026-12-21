#include <OsmAndCore/QtExtensions.h>

#include "TrackAnalysisService.h"
#include "TrackAnalysis.h"
#include "tracks/appearance/TrackAppearancePolicy.h"

#include <OsmAndCore/GpxDocument.h>
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <cmath>

namespace {
using Gpx = OsmAnd::GpxDocument;

void appendPoints(TrackAnalysis &analysis, const QList<OsmAnd::Ref<Gpx::WptPt>> &points)
{
    analysis.startSection();
    QPointF previous(qQNaN(), qQNaN());
    for (const auto &point : points) {
        const auto &position = point->position;
        if (!(std::abs(position.longitude) <= 180 && std::abs(position.latitude) <= 90)) {
            analysis.startSection();
            previous = QPointF(qQNaN(), qQNaN());
            continue;
        }
        const QPointF coordinate(position.longitude, position.latitude);
        analysis.add(*point, previous);
        // The render path retains its last coordinate when QPointF compares
        // equal, even though each point still contributes an analysis sample.
        if (!std::isfinite(previous.x()) || previous != coordinate)
            previous = coordinate;
    }
}

QVariantMap analyzeSegment(const QString &path, const QVariantMap &choice, const QVariantMap *split)
{
    bool valid = false;
    const int selected = choice.value(QStringLiteral("segment")).toInt(&valid);
    const auto revision = choice.value(QStringLiteral("revision")).toByteArray();
    QFile input(path);
    if (!valid || selected < 0 || revision.isEmpty() || !input.open(QIODevice::ReadOnly))
        return {};
    const auto source = input.readAll();
    if (input.error() != QFileDevice::NoError
        || QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex() != revision)
        return {};
    QBuffer buffer;
    buffer.setData(source);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    const auto document = Gpx::loadFrom(buffer);
    if (!document)
        return {};
    int index = 0;
    for (const auto &track : document->tracks) {
        for (const auto &segment : track->segments) {
            if (index++ != selected)
                continue;
            TrackAnalysis analysis;
            analysis.collectSamples = true;
            appendPoints(analysis, segment->points);
            return split ? TrackAnalysisService::intervals(analysis, *split) : analysis.chart();
        }
    }
    return {};
}
}

namespace TrackAnalysisService {
QVariantMap routeChart(const OsmAnd::GpxDocument *document)
{
    if (!document)
        return {};
    TrackAnalysis analysis;
    analysis.collectSamples = true;
    for (const auto &track : document->tracks) {
        for (const auto &segment : track->segments)
            appendPoints(analysis, segment->points);
    }
    auto chart = analysis.chart();
    if (chart.value(QStringLiteral("elevation")).toList().isEmpty())
        return {};
    chart.insert(QStringLiteral("speed"), QVariantList{});
    chart.insert(QStringLiteral("elapsed"), 0);
    return chart;
}

QVariantMap segmentChart(const QString &path, const QVariantMap &choice)
{
    return analyzeSegment(path, choice, nullptr);
}

QVariantMap segmentIntervals(const QString &path, const QVariantMap &choice,
                             const QString &type, double interval)
{
    const auto split = TrackAppearancePolicy::validatedSplit(type, interval);
    if (split.isEmpty() || type == QStringLiteral("no_split"))
        return {};
    return analyzeSegment(path, choice, &split);
}

QVariantMap intervals(const TrackAnalysis &analysis, const QVariantMap &split)
{
    const auto type = split.value(QStringLiteral("type")).toString();
    return type == QStringLiteral("uphill_downhill")
        ? TrackIntervals::slopeIntervals(analysis.sections)
        : TrackIntervals::intervals(analysis.sections, split.value(QStringLiteral("interval")).toDouble(),
                                    type == QStringLiteral("distance"));
}
}
