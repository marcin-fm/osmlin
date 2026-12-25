#include "TrackAppearancePolicy.h"

#include <QColor>
#include <QSet>
#include <QStringList>
#include <cmath>

namespace TrackAppearancePolicy {
bool validColor(const QString &color)
{
    return color.isEmpty() || QColor::isValidColorName(color);
}

bool validWidth(const QString &width)
{
    bool numeric = false;
    const int pixels = width.toInt(&numeric);
    return width.isEmpty() || width == QStringLiteral("thin") || width == QStringLiteral("medium")
        || width == QStringLiteral("bold") || (numeric && pixels >= 1 && pixels <= 24);
}

RestoredAppearance restoredAppearance(const QString &color, const QString &width)
{
    const auto parsedColor = QColor::fromString(color);
    const bool supportedWidth = !width.isEmpty() && validWidth(width);
    if (!parsedColor.isValid() && !supportedWidth)
        return {};
    return {
        parsedColor.isValid() ? parsedColor.name(QColor::HexArgb) : QString(),
        supportedWidth ? width : QString(),
        true
    };
}

bool gradientColoring(const QString &coloring)
{
    return coloring.isEmpty() || coloring == QStringLiteral("speed")
        || coloring == QStringLiteral("elevation") || coloring == QStringLiteral("slope");
}

bool routeInfoColoring(const QString &coloring)
{
    static const QSet<QString> supported{
        "routeInfo_surface", "routeInfo_roadClass", "routeInfo_smoothness",
        "routeInfo_tracktype", "routeInfo_winter_ice_road"
    };
    return supported.contains(coloring);
}

QVariantMap validatedSplit(const QString &type, double interval)
{
    const auto typeKey = QStringLiteral("type");
    const auto intervalKey = QStringLiteral("interval");
    if (type == QStringLiteral("no_split") || type == QStringLiteral("uphill_downhill"))
        return {{typeKey, type}, {intervalKey, 0}};
    if (!std::isfinite(interval) || interval < 1
        || (type != QStringLiteral("distance")
            && (type != QStringLiteral("time") || std::floor(interval) != interval)))
        return {};
    return {{typeKey, type}, {intervalKey, interval}};
}

BatchValidation validateBatch(const QVariantMap &changes)
{
    const auto coloring = changes.value(QStringLiteral("coloring")).toString();
    if (!validColor(changes.value(QStringLiteral("color")).toString())
        || !validWidth(changes.value(QStringLiteral("width")).toString())
        || (!gradientColoring(coloring) && !routeInfoColoring(coloring)))
        return {BatchError::Appearance, {}};

    static const QSet<QString> plainKeys{"color", "width", "coloring"};
    static const QSet<QString> boolKeys{"showArrows", "showStartFinish"};
    static const QSet<QString> numberKeys{"exaggeration", "fixedHeight"};
    static const QMap<QString, QStringList> choices{
        {"visualization", {"", "altitude", "speed", "fixed_height", "heart_rate", "cadence", "power", "temperature", "sensor_speed"}},
        {"lineStyle", {"solid", "dashed", "dotted"}},
        {"linePosition", {"", "top", "bottom", "top_bottom"}},
        {"wallColor", {"", "none", "solid", "upward_gradient", "downward_gradient", "altitude", "speed", "slope"}}
    };
    BatchValidation result;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        const auto &key = it.key();
        const auto &input = it.value();
        if (plainKeys.contains(key))
            continue;
        if (boolKeys.contains(key)) {
            if (input.metaType().id() == QMetaType::Bool)
                continue;
        } else if (numberKeys.contains(key)) {
            bool ok = false;
            const double number = input.toDouble(&ok);
            if (ok && std::isfinite(number) && number > 0 && number <= 10000)
                continue;
        } else if (const auto choice = choices.constFind(key); choice != choices.cend()) {
            if (choice->contains(input.toString()))
                continue;
        } else if (key == QStringLiteral("gradientPalette")) {
            const auto value = input.toString();
            if (!value.contains(u'/') && !value.contains(u'\\') && !value.contains(u".."))
                continue;
        } else if (key == QStringLiteral("split")) {
            const auto split = input.toMap();
            result.split = validatedSplit(split.value(QStringLiteral("type")).toString(),
                                          split.value(QStringLiteral("interval")).toDouble());
            if (result.split.isEmpty())
                return {BatchError::Interval, {}};
            continue;
        }
        return {BatchError::Appearance, {}};
    }
    return result;
}
}
