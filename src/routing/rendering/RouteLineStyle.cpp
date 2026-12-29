#include <OsmAndCore/QtExtensions.h>
#include "RouteLineStyle.h"

#include <OsmAndCore/Map/IMapStyle.h>
#include <OsmAndCore/Map/MapStyleBuiltinValueDefinitions.h>
#include <OsmAndCore/Map/MapStyleEvaluationResult.h>
#include <OsmAndCore/Map/MapStyleEvaluator.h>

namespace {

void setInputs(OsmAnd::MapStyleEvaluator &evaluator, bool night, int zoom)
{
    const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
    evaluator.setBooleanValue(definitions->id_INPUT_NIGHT_MODE, night);
    evaluator.setIntegerValue(definitions->id_INPUT_MINZOOM, zoom);
    evaluator.setIntegerValue(definitions->id_INPUT_MAXZOOM, zoom);
}

}

QPair<quint32, float> RouteLineStyle::ordinary(const std::shared_ptr<const OsmAnd::IMapStyle> &style, bool night,
                                              int zoom, float scale)
{
    const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
    OsmAnd::MapStyleEvaluator evaluator(style, scale);
    setInputs(evaluator, night, zoom);
    quint32 color = 0xff2678e5;
    float width = 12 * scale;
    OsmAnd::MapStyleEvaluationResult result(style->getValueDefinitionsCount());
    const auto attribute = style->getAttribute(QStringLiteral("route"));
    if (attribute && evaluator.evaluate(attribute, &result)) {
        result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
        result.getFloatValue(definitions->id_OUTPUT_STROKE_WIDTH, width);
    }
    // Styles can mix density-scaled points and fixed pixels. addLine expects logical units.
    return {color, width / scale};
}

QPair<quint32, float> RouteLineStyle::transit(const std::shared_ptr<const OsmAnd::IMapStyle> &style, bool night,
                                             int zoom, const RouteProvider::TransitLeg &leg)
{
    static const QHash<QString, QString> modeColors{
        {QStringLiteral("bus"), QStringLiteral("routeBusColor")},
        {QStringLiteral("ferry"), QStringLiteral("routeFerryColor")},
        {QStringLiteral("funicular"), QStringLiteral("routeFunicularColor")},
        {QStringLiteral("light_rail"), QStringLiteral("routeLightrailColor")},
        {QStringLiteral("monorail"), QStringLiteral("routeLightrailColor")},
        {QStringLiteral("railway"), QStringLiteral("routeTrainColor")},
        {QStringLiteral("share_taxi"), QStringLiteral("routeShareTaxiColor")},
        {QStringLiteral("subway"), QStringLiteral("routeTrainColor")},
        {QStringLiteral("train"), QStringLiteral("routeTrainColor")},
        {QStringLiteral("tram"), QStringLiteral("routeTramColor")},
        {QStringLiteral("trolleybus"), QStringLiteral("routeTrolleybusColor")},
    };
    const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
    OsmAnd::MapStyleEvaluator evaluator(style, 1);
    setInputs(evaluator, night, zoom);
    evaluator.setStringValue(definitions->id_INPUT_TAG, QStringLiteral("pt_line"));
    evaluator.setStringValue(definitions->id_INPUT_VALUE, leg.type);
    const auto lineStyle = leg.walking()
        ? (leg.estimated ? QStringLiteral("straightWalkingRouteLine") : QStringLiteral("walkingRouteLine"))
        : QStringLiteral("publicTransportLine");

    quint32 color = leg.walking() ? 0xff407ef5 : 0xcc2f7af5;
    float width = 8;
    OsmAnd::MapStyleEvaluationResult result(style->getValueDefinitionsCount());
    const auto attribute = style->getAttribute(lineStyle);
    if (attribute && evaluator.evaluate(attribute, &result)) {
        result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
        result.getFloatValue(definitions->id_OUTPUT_STROKE_WIDTH, width);
    }
    if (modeColors.contains(leg.type)) {
        const auto colorName = leg.colorAttribute.isEmpty() ? modeColors.value(leg.type) : leg.colorAttribute;
        const auto colorRule = style->getAttribute(colorName);
        OsmAnd::MapStyleEvaluationResult routeColor(style->getValueDefinitionsCount());
        if (colorRule && evaluator.evaluate(colorRule, &routeColor))
            routeColor.getIntegerValue(definitions->id_OUTPUT_ATTR_COLOR_VALUE, color);
    }
    return {color, width};
}
