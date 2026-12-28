#include <OsmAndCore/Map/IMapStyle.h>

#include "RouteLayers.h"

#include <QCoreApplication>
#include <algorithm>

namespace {
struct Option {
    const char *value;
    const char *label;
};

struct Layer {
    const char *id;
    const char *label;
    const char *optionLabel = nullptr;
    QList<Option> options;
};

const QList<Layer> &layers()
{
    // See RouteLayersHelper and RenderingPropertyAttr in OsmAnd for Android.
    static const QList<Layer> catalog{
        {"showCycleRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Cycling"),
         QT_TRANSLATE_NOOP("RouteLayers", "Show node networks"),
         {{"false", nullptr}, {"true", nullptr}}},
        {"showMtbRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Mountain biking"),
         QT_TRANSLATE_NOOP("RouteLayers", "Classification"),
         {{"showMtbScale", QT_TRANSLATE_NOOP("RouteLayers", "MTB scale")},
          {"showMtbScaleIMBATrails", QT_TRANSLATE_NOOP("RouteLayers", "IMBA scale")}}},
        {"hikingRoutesOSMC", QT_TRANSLATE_NOOP("RouteLayers", "Hiking"),
         QT_TRANSLATE_NOOP("RouteLayers", "Classification"),
         {{"walkingRoutesOSMC", QT_TRANSLATE_NOOP("RouteLayers", "OSMC")},
          {"walkingRoutesScopeOSMC", QT_TRANSLATE_NOOP("RouteLayers", "Network affiliation")},
          {"walkingRoutesOSMCNodes", QT_TRANSLATE_NOOP("RouteLayers", "Node networks")}}},
        {"alpineHiking", QT_TRANSLATE_NOOP("RouteLayers", "Alpine hiking"),
         QT_TRANSLATE_NOOP("RouteLayers", "Difficulty scale"),
         {{"sacScale", QT_TRANSLATE_NOOP("RouteLayers", "SAC")},
          {"caiScale", QT_TRANSLATE_NOOP("RouteLayers", "CAI")}}},
        {"pisteRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Ski routes")},
        {"horseRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Horse riding")},
        {"whiteWaterSports", QT_TRANSLATE_NOOP("RouteLayers", "Whitewater sports")},
        {"showRunningRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Running")},
        {"showFitnessTrails", QT_TRANSLATE_NOOP("RouteLayers", "Fitness trails")},
        {"showDirtbikeTrails", QT_TRANSLATE_NOOP("RouteLayers", "Dirt bike trails")},
        {"showClimbingRoutes", QT_TRANSLATE_NOOP("RouteLayers", "Climbing")}
    };
    return catalog;
}

QString translate(const char *text)
{
    return QCoreApplication::translate("RouteLayers", text);
}

bool hasParameter(const OsmAnd::IMapStyle &style, const QString &id,
                   OsmAnd::MapStyleValueDataType type)
{
    const auto parameter = style.getParameter(id);
    return parameter && parameter->getDataType() == type;
}

bool hasChoice(const OsmAnd::IMapStyle &style, const QString &id, const QString &value)
{
    const auto parameter = style.getParameter(id);
    if (!parameter || parameter->getDataType() != OsmAnd::MapStyleValueDataType::String)
        return false;
    for (const auto &candidate : parameter->getPossibleValues()) {
        if (style.getStringById(candidate.asSimple.asUInt) == value)
            return true;
    }
    return false;
}

bool supportsOption(const OsmAnd::IMapStyle &style, const QString &id, const QString &value)
{
    if (id == QLatin1String("showCycleRoutes"))
        return hasParameter(style, QStringLiteral("showCycleNodeNetworkRoutes"), OsmAnd::MapStyleValueDataType::Boolean);
    if (id == QLatin1String("showMtbRoutes"))
        return hasParameter(style, value, OsmAnd::MapStyleValueDataType::Boolean);
    if (id == QLatin1String("alpineHiking"))
        return hasChoice(style, QStringLiteral("alpineHikingScaleScheme"), value);
    return hasChoice(style, id, value);
}

bool supportsLayer(const OsmAnd::IMapStyle &style, const QString &id)
{
    using Type = OsmAnd::MapStyleValueDataType;
    return hasParameter(style, id, id == QLatin1String("hikingRoutesOSMC") ? Type::String : Type::Boolean);
}

QString effectiveOption(const Layer &layer, const QString &id, const QString &preferred,
                        const OsmAnd::IMapStyle &style)
{
    if (!preferred.isEmpty() && supportsOption(style, id, preferred))
        return preferred;
    for (const auto &option : layer.options) {
        const auto value = QString::fromLatin1(option.value);
        if (supportsOption(style, id, value))
            return value;
    }
    return {};
}

bool supportsLayer(const QString &id, const QString &option, const OsmAnd::IMapStyle &style)
{
    return supportsLayer(style, id)
        && (id != QLatin1String("hikingRoutesOSMC") || !option.isEmpty());
}
}

QVariantList RouteLayers::choices(const OsmAnd::IMapStyle &style)
{
    QVariantList choices;
    for (const auto &layer : layers()) {
        const auto id = QString::fromLatin1(layer.id);
        const auto option = effectiveOption(layer, id, {}, style);
        const bool supported = supportsLayer(id, option, style);
        QVariantMap choice{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), translate(layer.label)},
            {QStringLiteral("supported"), supported},
            {QStringLiteral("defaultOption"), option}
        };
        if (layer.optionLabel) {
            choice.insert(QStringLiteral("optionLabel"), translate(layer.optionLabel));
            QVariantList options;
            for (const auto &option : layer.options) {
                const auto value = QString::fromLatin1(option.value);
                if (!option.label || !supportsOption(style, id, value))
                    continue;
                options.append(QVariantMap{
                    {QStringLiteral("value"), value},
                    {QStringLiteral("name"), translate(option.label)}
                });
            }
            choice.insert(QStringLiteral("options"), options);
        }
        choices.append(choice);
    }
    return choices;
}

QVariantList RouteLayers::classChoices(const OsmAnd::IMapStyle &style)
{
    QVariantList result;
    for (const auto &item : style.getSymbolClasses()) {
        const auto id = style.getStringById(item->getNameId());
        if (!id.startsWith(QLatin1String(".route.")))
            continue;
        result.append(QVariantMap{{QStringLiteral("id"), id},
            {QStringLiteral("name"), item->getTitle().isEmpty() ? id : item->getTitle()},
            {QStringLiteral("defaultEnabled"), item->getDefaultSetting()},
            {QStringLiteral("depth"), id.count(QLatin1Char('.')) - 2}});
    }
    std::sort(result.begin(), result.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("id")).toString()
            < b.toMap().value(QStringLiteral("id")).toString();
    });
    return result;
}

RouteLayers RouteLayers::fromSettings(const QVariantMap &settings)
{
    RouteLayers result;
    for (const auto &id : settings.value(QStringLiteral("enabled")).toStringList())
        result.setEnabled(id, true);
    const auto options = settings.value(QStringLiteral("options")).toMap();
    for (auto it = options.cbegin(); it != options.cend(); ++it)
        result.setOption(it.key(), it.value().toString());
    const auto classes = settings.value(QStringLiteral("classes")).toMap();
    for (auto it = classes.cbegin(); it != classes.cend(); ++it) {
        if (it.value().metaType().id() == QMetaType::Bool)
            result.setClassEnabled(it.key(), it.value().toBool());
    }
    return result;
}

QVariantMap RouteLayers::settings() const
{
    QVariantMap options;
    for (auto it = m_options.cbegin(); it != m_options.cend(); ++it)
        options.insert(it.key(), it.value());
    return {{QStringLiteral("enabled"), m_enabled}, {QStringLiteral("options"), options},
            {QStringLiteral("classes"), m_classes}};
}

bool RouteLayers::setClassEnabled(const QString &id, bool enabled)
{
    if (!id.startsWith(QLatin1String(".route.")))
        return false;
    m_classes.insert(id, enabled);
    return true;
}

bool RouteLayers::setEnabled(const QString &id, bool enabled, const OsmAnd::IMapStyle *style)
{
    for (const auto &layer : layers()) {
        if (id != QLatin1String(layer.id))
            continue;
        if (enabled && style
            && !supportsLayer(id, effectiveOption(layer, id, {}, *style), *style))
            return false;
        if (!enabled)
            m_enabled.removeAll(id);
        else if (!m_enabled.contains(id)) {
            m_enabled.append(id);
            m_enabled.sort();
        }
        return true;
    }
    return false;
}

bool RouteLayers::setOption(const QString &id, const QString &value)
{
    for (const auto &layer : layers()) {
        if (id != QLatin1String(layer.id))
            continue;
        for (const auto &option : layer.options) {
            if (value != QLatin1String(option.value))
                continue;
            if (value == QLatin1String(layer.options.first().value))
                m_options.remove(id);
            else
                m_options.insert(id, value);
            return true;
        }
    }
    return false;
}

void RouteLayers::addTo(QHash<QString, QString> &settings, const OsmAnd::IMapStyle &style) const
{
    for (auto it = m_classes.cbegin(); it != m_classes.cend(); ++it) {
        if (style.getSymbolClass(it.key()))
            settings.insert(it.key(), it.value().toBool() ? QStringLiteral("true") : QStringLiteral("false"));
    }
    using Type = OsmAnd::MapStyleValueDataType;
    const auto setBoolean = [&settings, &style](const QString &attribute, bool value) {
        if (hasParameter(style, attribute, Type::Boolean))
            settings.insert(attribute, value ? QStringLiteral("true") : QStringLiteral("false"));
    };
    for (const auto &layer : layers()) {
        const auto id = QString::fromLatin1(layer.id);
        if (!supportsLayer(style, id))
            continue;
        const bool enabled = m_enabled.contains(id);
        const auto option = effectiveOption(layer, id, m_options.value(id), style);
        if (id == QLatin1String("hikingRoutesOSMC")) {
            if (enabled && !option.isEmpty())
                settings.insert(id, option);
            continue;
        }
        setBoolean(id, enabled);
        if (id == QLatin1String("showCycleRoutes")) {
            setBoolean(QStringLiteral("showCycleNodeNetworkRoutes"), enabled && option == QLatin1String("true"));
        } else if (id == QLatin1String("showMtbRoutes")) {
            for (const auto &classification : layer.options) {
                const auto attr = QString::fromLatin1(classification.value);
                setBoolean(attr, enabled && option == attr);
            }
        } else if (id == QLatin1String("alpineHiking") && enabled && !option.isEmpty()) {
            settings.insert(QStringLiteral("alpineHikingScaleScheme"), option);
        } else if (id == QLatin1String("pisteRoutes")) {
            setBoolean(QStringLiteral("showSkiSlopes"), enabled);
        }
    }
}
