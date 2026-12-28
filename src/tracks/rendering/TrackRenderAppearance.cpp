#include <OsmAndCore/QtExtensions.h>

#include "TrackRenderAppearance.h"

#include <GeographicLib/Geodesic.hpp>
#include <QColor>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using TrackPaletteStops = TrackPaletteFiles::Stops;

static QRgb interpolateTrackColor(const TrackPaletteStops &stops, double value)
{
    const auto upper = std::lower_bound(stops.cbegin(), stops.cend(), value,
        [](const auto &entry, double x) { return entry.first < x; });
    if (upper == stops.cbegin())
        return upper->second.rgba();
    if (upper == stops.cend())
        return stops.last().second.rgba();
    const auto lower = upper - 1;
    const double t = (value - lower->first) / (upper->first - lower->first);
    const auto a = lower->second, b = upper->second;
    return QColor(int(a.red() + t * (b.red() - a.red())),
                  int(a.green() + t * (b.green() - a.green())),
                  int(a.blue() + t * (b.blue() - a.blue())),
                  int(a.alpha() + t * (b.alpha() - a.alpha()))).rgba();
}
static std::pair<double, double> gradientRange(const QList<Tracks::Segment> &displaySegments,
                                               bool speedColoring, bool elevationColoring)
{
    double maximum = 0;
    double minimum = std::numeric_limits<double>::infinity();
    if (speedColoring)
        for (const auto &segment : displaySegments)
            for (double speed : segment.speeds)
                if (std::isfinite(speed) && speed > maximum)
                    maximum = speed;
    if (elevationColoring) {
        double highest = -std::numeric_limits<double>::infinity();
        for (const auto &segment : displaySegments)
            for (double elevation : segment.elevations)
                if (std::isfinite(elevation)) {
                    minimum = std::min(minimum, elevation);
                    highest = std::max(highest, elevation);
                }
        if (std::isfinite(minimum))
            maximum = std::max(highest, minimum + 50.0);
    }
    return {minimum, maximum};
}

QList<Tracks::Segment> TrackRenderAppearance::apply(const QList<Tracks::Segment> &displaySegments,
                                                     const QVariantMap &appearance,
                                                     const TrackPaletteFiles::Palette &palette,
                                                     const TrackSlopeDisplay::TrackSlopes *slopes)
{
    QList<Tracks::Segment> segments;
    const auto color = QColor::fromString(appearance.value(QStringLiteral("color")).toString());
    const auto width = appearance.value(QStringLiteral("width")).toString();
    const auto coloring = appearance.value(QStringLiteral("coloring")).toString();
    const bool speedColoring = coloring == u"speed";
    const bool elevationColoring = coloring == u"elevation";
    const bool slopeColoring = coloring == u"slope";
    const bool relativeSlope = palette.relativeSlope;
    const auto [minimum, maximum] = gradientRange(displaySegments, speedColoring, elevationColoring);
    int segmentIndex = 0;
    for (auto segment : displaySegments) {
        if (slopeColoring && slopes) {
            const auto &series = *slopes;
            if (segmentIndex < series.segments.size()
                && series.segments[segmentIndex].size() == segment.points.size()) {
                static const TrackPaletteStops defaultSlopeColors{
                    {-1, QColor(0, 0, 255)}, {-0.15, QColor(0, 255, 255)}, {-0.05, QColor(46, 185, 0)},
                    {0, QColor(200, 200, 200)}, {0.05, QColor(255, 222, 2)},
                    {0.15, QColor(255, 1, 1)}, {1, QColor(130, 1, 255)}};
                const auto &stops = palette.stops.isEmpty() ? defaultSlopeColors : palette.stops;
                for (double value : series.segments[segmentIndex]) {
                    if (relativeSlope)
                        value /= value < 0 ? series.downhillScale : series.uphillScale;
                    segment.colors.append(std::isfinite(value) ? interpolateTrackColor(stops, value)
                                                              : palette.missingColor);
                }
            }
        }
        const auto importedRouteInfo = appearance.value(QStringLiteral("coloring"),
            appearance.value(QStringLiteral("unsupportedColoring"))).toString();
        if (importedRouteInfo.startsWith(QStringLiteral("route_info_")))
            segment.routeInfoAttribute = QStringLiteral("routeInfo_") + importedRouteInfo.mid(11);
        else if (importedRouteInfo.startsWith(QStringLiteral("routeInfo_")))
            segment.routeInfoAttribute = importedRouteInfo;
        segment.showArrows = appearance.value(QStringLiteral("showArrows"), false).toBool();
        const bool showEndpoints = appearance.value(QStringLiteral("showStartFinish"), true).toBool();
        segment.start = showEndpoints && segmentIndex == 0;
        segment.finish = showEndpoints && segmentIndex == displaySegments.size() - 1;
        ++segmentIndex;
        segment.visualization = appearance.value(QStringLiteral("visualization")).toString();
        segment.lineStyle = appearance.value(QStringLiteral("lineStyle"), QStringLiteral("solid")).toString();
        segment.linePosition = appearance.value(QStringLiteral("linePosition"), QStringLiteral("top")).toString();
        segment.wallColor = appearance.value(QStringLiteral("wallColor"), QStringLiteral("none")).toString();
        segment.exaggeration = appearance.value(QStringLiteral("exaggeration"), 1.0).toDouble();
        segment.fixedHeight = appearance.value(QStringLiteral("fixedHeight"), 1000.0).toDouble();
        if (color.isValid())
            segment.color = color.rgba();
        if (!width.isEmpty())
            segment.width = width;
        if (speedColoring || elevationColoring) {
            const auto &values = speedColoring ? segment.speeds : segment.elevations;
            for (double value : values) {
                if (!std::isfinite(value) || (speedColoring && (value < 0 || maximum <= 0))
                    || (elevationColoring && !std::isfinite(minimum))) {
                    segment.colors.append(0xffc8c8c8);
                    continue;
                }
                const double ratio = speedColoring ? std::min(1.0, value / maximum)
                                                   : std::clamp((value - minimum) / (maximum - minimum), 0.0, 1.0);
                if (!palette.stops.isEmpty()) {
                    segment.colors.append(interpolateTrackColor(palette.stops, ratio));
                    continue;
                }
                const QColor from = ratio <= 0.5 ? QColor(90, 220, 95) : QColor(212, 239, 50);
                const QColor to = ratio <= 0.5 ? QColor(212, 239, 50) : QColor(243, 55, 77);
                const double t = ratio <= 0.5 ? ratio * 2 : (ratio - 0.5) * 2;
                segment.colors.append(QColor(int(from.red() + t * (to.red() - from.red())),
                                             int(from.green() + t * (to.green() - from.green())),
                                             int(from.blue() + t * (to.blue() - from.blue()))).rgba());
            }
        }
        if (segment.wallColor == QStringLiteral("altitude") || segment.wallColor == QStringLiteral("speed")
            || segment.wallColor == QStringLiteral("slope")) {
            QList<double> values;
            for (qsizetype i = 0; i < segment.points.size(); ++i) {
                double value = segment.wallColor == QStringLiteral("speed") ? segment.speeds.value(i)
                    : segment.elevations.value(i);
                if (segment.wallColor == QStringLiteral("slope")) {
                    value = 0;
                    if (i > 0) {
                        const auto a = segment.points.at(i - 1), b = segment.points.at(i);
                        double distance = 0;
                        GeographicLib::Geodesic::WGS84().Inverse(a.y(), a.x(), b.y(), b.x(), distance);
                        if (distance > 0)
                            value = 100 * (segment.elevations.at(i) - segment.elevations.at(i - 1)) / distance;
                    }
                }
                values.append(value);
            }
            double low = std::numeric_limits<double>::infinity(), high = -low;
            for (double value : values)
                if (std::isfinite(value)) {
                    low = std::min(low, value);
                    high = std::max(high, value);
                }
            for (double value : values) {
                const double ratio = std::isfinite(value) && high > low
                    ? std::clamp((value - low) / (high - low), 0.0, 1.0) : 0.5;
                segment.wallColors.append(QColor::fromHsvF((1 - ratio) / 3, 0.8, 0.9).rgba());
            }
        }
        segments.append(std::move(segment));
    }
    return segments;
}
