#include <OsmAndCore/QtExtensions.h>
#include "RouteInfoClassifier.h"

#include <OsmAndCore/Map/MapStyleBuiltinValueDefinitions.h>
#include <OsmAndCore/Map/MapStyleEvaluationResult.h>
#include <OsmAndCore/Map/MapStyleEvaluator.h>
#include <OsmAndCore/Map/MapPresentationEnvironment.h>

std::optional<RouteInfoClassifier::Result> RouteInfoClassifier::classify(
    const std::shared_ptr<const OsmAnd::IMapStyle> &current,
    const std::shared_ptr<const OsmAnd::IMapStyle> &fallback,
    const QString &attribute, const Tags &tags, bool night,
    const QHash<QString, QString> &settings)
{
    QString mainTag, mainValue, additional;
    for (const auto &tag : tags) {
        if (tag.first == QLatin1String("highway") || tag.first == QLatin1String("route")
            || tag.first == QLatin1String("railway") || tag.first == QLatin1String("aeroway")
            || tag.first == QLatin1String("aerialway") || tag.first == QLatin1String("piste:type")) {
            if (mainTag.isEmpty()) {
                mainTag = tag.first;
                mainValue = tag.second;
            }
        } else {
            additional += tag.first + QLatin1Char('=') + tag.second + QLatin1Char(';');
        }
    }
    const auto defs = OsmAnd::MapStyleBuiltinValueDefinitions::get();
    const auto evaluate = [&](const std::shared_ptr<const OsmAnd::IMapStyle> &style, bool isFallback)
        -> std::optional<Result> {
        if (!style)
            return std::nullopt;
        const auto rule = style->getAttribute(attribute);
        if (!rule)
            return std::nullopt;
        OsmAnd::MapStyleEvaluator evaluator(style, 1.0f);
        OsmAnd::MapPresentationEnvironment environment(style);
        environment.setSettings(settings);
        environment.applyTo(evaluator);
        evaluator.setBooleanValue(defs->id_INPUT_TEST, true);
        evaluator.setStringValue(defs->id_INPUT_TAG, mainTag);
        evaluator.setStringValue(defs->id_INPUT_VALUE, mainValue);
        evaluator.setBooleanValue(defs->id_INPUT_NIGHT_MODE, night);
        OsmAnd::MapStyleEvaluationResult output;
        if (!evaluator.evaluateRouteAttribute(rule, additional, &output))
            return std::nullopt;
        Result result;
        result.usedFallback = isFallback;
        if (!output.getStringValue(defs->id_OUTPUT_ATTR_STRING_VALUE, result.name))
            result.name = QStringLiteral("undefined");
        output.getIntegerValue(defs->id_OUTPUT_ATTR_COLOR_VALUE, result.color);
        return result;
    };
    if (const auto result = evaluate(current, false))
        return result;
    return evaluate(fallback, true);
}
