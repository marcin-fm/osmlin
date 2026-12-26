#include <OsmAndCore/QtExtensions.h>
#include "RouteInfoClassifier.h"
#include "RouteInfoRangeLookup.h"

#include <OsmAndCore/Map/MapStyleBuiltinValueDefinitions.h>
#include <OsmAndCore/Map/MapStyleEvaluationResult.h>
#include <OsmAndCore/Map/MapStyleEvaluator.h>
#include <OsmAndCore/Map/MapPresentationEnvironment.h>

std::optional<QList<quint32>> RouteInfoClassifier::colorsForPoints(const ColorInput &input)
{
    if (input.attribute.isEmpty() || input.ranges.isEmpty()
        || input.indices.size() != input.pointCount || input.firstIndices.size() != input.pointCount)
        return std::nullopt;

    QList<quint32> colors;
    const RouteInfoRange *previousRange = nullptr;
    quint32 previousColor = 0;
    for (qsizetype i = 0; i + 1 < input.indices.size(); ++i) {
        const auto *matched = findRouteInfoRange(input.ranges, input.indices.at(i), input.firstIndices.at(i + 1));
        if (!matched)
            return std::nullopt;
        if (matched != previousRange) {
            const auto value = classify(input.style, input.fallbackStyle,
                input.attribute, matched->tags, input.night, input.settings);
            if (!value)
                return std::nullopt;
            // Android's ColorPalette.LIGHT_GREY is used per road when
            // the matched route-info attribute has no color.
            previousColor = value->color ? value->color : 0xffc8c8c8;
            previousRange = matched;
        }
        colors.append(previousColor);
    }
    if (colors.isEmpty())
        return std::nullopt;
    colors.append(colors.last());
    return colors;
}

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
