#include <OsmAndCore/QtExtensions.h>

#include "TrackRenderer.h"
#include "tracks/recording/TrackRecorder.h"
#include "map/MapRenderAttributes.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"
#include "tracks/route-info/RouteInfoClassifier.h"
#include "routing/rendering/RouteLayers.h"

#include <OsmAndCore/Map/MapStyleBuiltinValueDefinitions.h>
#include <OsmAndCore/Map/MapStyleEvaluationResult.h>
#include <OsmAndCore/Map/MapStyleEvaluator.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <algorithm>
#include <utility>

using namespace MapRenderPrimitives;
using namespace MarkerArtwork;

namespace {
QPair<quint32, float> trackStyle(const QString &width, int zoom, bool night,
                                 const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style)
{
    const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
    OsmAnd::MapStyleEvaluator evaluator(style, 1);
    evaluator.setBooleanValue(definitions->id_INPUT_NIGHT_MODE, night);
    evaluator.setIntegerValue(definitions->id_INPUT_MINZOOM, zoom);
    evaluator.setIntegerValue(definitions->id_INPUT_MAXZOOM, zoom);
    const auto widthId = style->getValueDefinitionIdByName(QStringLiteral("currentTrackWidth"));
    bool custom = false;
    const int pixels = width.toInt(&custom);
    if (!width.isEmpty() && !custom && widthId >= 0)
        evaluator.setStringValue(widthId, width);

    quint32 color = 0xffff0000;
    float stroke = 2;
    OsmAnd::MapStyleEvaluationResult result(style->getValueDefinitionsCount());
    const auto attribute = style->getAttribute(QStringLiteral("gpx"));
    if (attribute && evaluator.evaluate(attribute, &result)) {
        result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
        result.getFloatValue(definitions->id_OUTPUT_STROKE_WIDTH, stroke);
    }
    return {color, custom && pixels > 0 ? float(qMin(pixels, 48)) : stroke};
}
}

void TrackRenderer::synchronize(quint64 revision, quint64 waypointRevision, const Tracks *tracks,
                                const TrackRecorder *recorder)
{
    if (m_revision != revision) {
        m_revision = revision;
        m_tracks = tracks ? tracks->visibleSegments() : QList<Tracks::Segment>();
        if (recorder)
            m_tracks.append(recorder->visibleSegments());
        m_pending = true;
    }
    if (m_waypointRevision != waypointRevision) {
        m_waypointRevision = waypointRevision;
        m_waypoints = tracks ? tracks->visibleWaypointPins() : QList<Tracks::WaypointPin>();
        if (recorder && recorder->shown()) {
            for (const auto &entry : recorder->waypoints()) {
                const auto waypoint = entry.toMap();
                m_waypoints.append({waypoint.value(QStringLiteral("location")).toPointF(), {}, waypoint});
            }
        }
        m_waypointsPending = true;
    }
}

void TrackRenderer::update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                           const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style,
                           const std::shared_ptr<OsmAnd::MapStylesCollection> &styles, bool night,
                           const QStringList &options, const QVariantMap &attributes, const RouteLayers &routeLayers)
{
    if (std::exchange(m_pending, false) || (zoom != m_zoom && !m_tracks.isEmpty())) {
        m_zoom = zoom;
        removeSymbolsProvider(renderer, m_lines);
        removeSymbolsProvider(renderer, m_endpoints);
        if (!m_tracks.isEmpty()) {
            const bool raised = std::any_of(m_tracks.cbegin(), m_tracks.cend(), [](const Tracks::Segment &segment) {
                return !segment.visualization.isEmpty();
            });
            // Core adds and removes its flat elevation provider with volumetric
            // collections, while retaining any provider backed by heightmap data.
            m_lines = std::make_shared<OsmAnd::VectorLinesCollection>(raised);
            m_endpoints = std::make_shared<OsmAnd::MapMarkersCollection>();
            int order = -50000;
            QHash<QString, QPair<quint32, float>> cachedStyles;
            const auto fallbackStyle = styles->getResolvedStyleByName(QStringLiteral("default"));
            QHash<QString, QString> renderSettings;
            for (const auto &option : options)
                renderSettings.insert(option, QStringLiteral("true"));
            if (style) {
                routeLayers.addTo(renderSettings, *style);
                MapRenderAttributes::apply(renderSettings, *style, attributes);
            }
            for (const auto &segment : std::as_const(m_tracks)) {
                auto cached = cachedStyles.constFind(segment.width);
                if (cached == cachedStyles.cend())
                    cached = cachedStyles.insert(segment.width, trackStyle(segment.width, zoom, night, style));
                const auto [color, width] = cached.value();
                auto colors = segment.colors;
                bool solidColors = false;
                if (const auto routeColors = RouteInfoClassifier::colorsForPoints({
                        segment.routeInfo, segment.originalIndices, segment.originalFirstIndices, segment.points.size(),
                        segment.routeInfoAttribute, style, fallbackStyle, night, renderSettings})) {
                    colors = *routeColors;
                    solidColors = true;
                }
                addLine(scale, m_lines, segment.points, segment.color ? segment.color : color, 0, width, order++,
                        false, colors, segment.showArrows, &segment, solidColors);
                if (!segment.points.isEmpty()) {
                    for (const bool start : {true, false}) {
                        if (!(start ? segment.start : segment.finish))
                            continue;
                        const auto point = start ? segment.points.first() : segment.points.last();
                        OsmAnd::MapMarkerBuilder().setMarkerId(order++).setBaseOrder(-50001)
                            .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()}))
                            .setPinIcon(placePin(scale, start ? QColor("#2eaa54") : QColor("#d43535")))
                            .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                            .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                            .buildAndAddToCollection(m_endpoints);
                    }
                }
            }
            renderer.addSymbolsProvider(m_lines);
            renderer.addSymbolsProvider(m_endpoints);
        }
    }
    const bool showWaypoints = zoom >= WaypointMinimumZoom && !m_waypoints.isEmpty();
    if (std::exchange(m_waypointsPending, false) || showWaypoints != bool(m_pins)) {
        removeSymbolsProvider(renderer, m_pins);
        if (showWaypoints) {
            m_pins = std::make_shared<OsmAnd::MapMarkersCollection>();
            int markerId = 0;
            for (const auto &pin : std::as_const(m_waypoints)) {
                const auto color = QColor(pin.waypoint.value(QStringLiteral("effective_color"),
                                                              pin.waypoint.value(QStringLiteral("color"))).toString());
                const auto icon = favoritePin(scale, color.isValid() ? color : QColor(QStringLiteral("#d00d0d")),
                                              pin.waypoint.value(QStringLiteral("effective_background"),
                                                                 pin.waypoint.value(QStringLiteral("background"))).toString(),
                                              pin.waypoint.value(QStringLiteral("effective_icon"),
                                                                 pin.waypoint.value(QStringLiteral("icon"))).toString());
                addCenteredPin(m_pins, markerId++,
                    OsmAnd::Utilities::convertLatLonTo31(pinLocation(pin)), -190000, icon, true);
            }
            renderer.addSymbolsProvider(m_pins, true);
        }
    }
}

std::optional<Tracks::WaypointPin> TrackRenderer::waypointAt(OsmAnd::IMapRenderer &renderer,
                                                             const OsmAnd::PointI &point, qreal scale) const
{
    if (qRound(renderer.getZoom()) < WaypointMinimumZoom)
        return std::nullopt;
    const auto *pin = nearestPin(renderer, scale, point, m_waypoints);
    return pin ? std::optional<Tracks::WaypointPin>(*pin) : std::nullopt;
}
