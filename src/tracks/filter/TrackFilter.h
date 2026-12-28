#pragma once

#include <QtGlobal>
#include <QVariantMap>
#include <memory>
#include <optional>

namespace OsmAnd
{
class GpxDocument;
}

namespace TrackFilter
{
struct Range
{
    double minimum;
    double maximum;
};

struct Options
{
    int smoothingMeters = 0;
    std::optional<Range> speed;
    std::optional<Range> altitude;
    std::optional<double> maximumHdop;
};

struct Limits
{
    std::optional<Range> speed;
    std::optional<Range> altitude;
    std::optional<Range> hdop;
};

struct Result
{
    std::shared_ptr<OsmAnd::GpxDocument> document;
    qsizetype inputPoints = 0;
    qsizetype retainedPoints = 0;
};

Limits limits(const OsmAnd::GpxDocument &source);
std::optional<Options> parseOptions(const QVariantMap &input);
Result apply(const OsmAnd::GpxDocument &source, const Options &options);
// Saved copies carry the selected filter in OsmAnd GPX extensions; previews do not.
Result applyForSavedCopy(const OsmAnd::GpxDocument &source, const Options &options);
}
