#include <OsmAndCore/Map/IMapStyle.h>

#include "MapRenderAttributes.h"

#include <QSet>

#include <algorithm>

namespace {
using Type = OsmAnd::MapStyleValueDataType;
using Parameter = OsmAnd::IMapStyle::IParameter;

const auto lighting = QStringLiteral("streetLighting");
const auto lightingNight = QStringLiteral("streetLightingNight");

QString groupFor(const Parameter &parameter, const QString &id)
{
    const auto category = parameter.getCategory();
    if (id == QLatin1String("roadStyle"))
        return QStringLiteral("other");
    if (id == QLatin1String("depthContours") || id == QLatin1String("depthContourWidth")
        || id == QLatin1String("depthContourColorScheme"))
        return QStringLiteral("depth");
    // Android exposes boolean transport rendering properties as line types.
    // Stops are a separate overlay in osmlin and must not be overridden here.
    if (category == QLatin1String("transport"))
        return parameter.getDataType() == Type::Boolean && id != MapRenderAttributes::transportStopsOption
            ? QStringLiteral("transport") : QString();
    static const QSet<QString> excludedGroups{
        QStringLiteral("ui_hidden"), QStringLiteral("routes"),
        QStringLiteral("osm_assistant"), QStringLiteral("3D Buildings")
    };
    static const QSet<QString> dedicatedProperties{
        lightingNight, QStringLiteral("nightMode"), QStringLiteral("appMode"),
        QStringLiteral("baseAppMode"), QStringLiteral("engine_v1"),
        QStringLiteral("alpineHiking"), QStringLiteral("alpineHikingScaleScheme"),
        QStringLiteral("currentTrackColor"), QStringLiteral("currentTrackWidth"),
        QStringLiteral("contourLines"), QStringLiteral("contourWidth"),
        QStringLiteral("contourDensity"), QStringLiteral("contourLabelDirection"),
        QStringLiteral("contourColorScheme")
    };
    if (excludedGroups.contains(category) || dedicatedProperties.contains(id))
        return {};
    if (parameter.getDataType() == Type::Boolean
        && (category == QLatin1String("details") || category == QLatin1String("hide")))
        return category;
    return QStringLiteral("other");
}

QStringList availableValues(const OsmAnd::IMapStyle &style, const Parameter &parameter)
{
    QStringList values;
    if (parameter.getDataType() != Type::String)
        return values;
    for (const auto &constant : parameter.getPossibleValues()) {
        const auto value = style.getStringById(constant.asSimple.asUInt);
        if (!value.isEmpty() && !values.contains(value))
            values.append(value);
    }
    return values;
}

bool validValue(const OsmAnd::IMapStyle &style, const QString &id, const QString &value)
{
    const auto parameter = style.getParameter(id);
    if (!parameter)
        return false;
    if (id == lightingNight)
        return parameter->getDataType() == Type::Boolean && value == QLatin1String("true");
    if (groupFor(*parameter, id).isEmpty())
        return false;
    if (parameter->getDataType() == Type::Boolean)
        return value == QLatin1String("true") || value == QLatin1String("false");
    const auto values = availableValues(style, *parameter);
    return !values.isEmpty() && (value.isEmpty() || values.contains(value));
}
}

QStringList MapRenderAttributes::normalizeOptions(QStringList options)
{
    // The palette and topography settings own these values.
    options.removeAll(QStringLiteral("nightMode"));
    options.removeAll(QStringLiteral("contourLines"));
    options.removeDuplicates();
    options.sort();
    return options;
}

QVariantMap MapRenderAttributes::merged(const QStringList &options, const QVariantMap &attributes)
{
    QVariantMap result;
    for (const auto &option : options)
        result.insert(option, QStringLiteral("true"));
    for (auto it = attributes.cbegin(); it != attributes.cend(); ++it)
        result.insert(it.key(), it.value());
    return result;
}

void MapRenderAttributes::suppressTransport(QStringList &options, QVariantMap &attributes,
                                            const QVariantList &transportChoices)
{
    options.removeAll(transportStopsOption);
    for (const auto &item : transportChoices) {
        const auto id = item.toMap().value(QStringLiteral("id")).toString();
        options.removeAll(id);
        attributes.insert(id, QStringLiteral("false"));
    }
}

QHash<QString, QString> MapRenderAttributes::baseSettings(const QStringList &options, bool night, int contourZoom)
{
    QHash<QString, QString> settings{
        {QStringLiteral("nightMode"), night ? QStringLiteral("true") : QStringLiteral("false")},
        {QStringLiteral("contourLines"), contourZoom ? QString::number(contourZoom) : QStringLiteral("disabled")}
    };
    for (const auto &option : options) {
        if (option != transportStopsOption)
            settings.insert(option, QStringLiteral("true"));
    }
    return settings;
}

QVariantList MapRenderAttributes::choices(const OsmAnd::IMapStyle &style, const QString &group)
{
    if (group.isEmpty())
        return {};
    QVariantList result;
    const auto nightOption = style.getParameter(lightingNight);
    const auto parameters = style.getParameters();
    for (const auto &parameter : parameters) {
        const auto id = style.getStringById(parameter->getNameId());
        if (groupFor(*parameter, id) != group)
            continue;
        const bool boolean = parameter->getDataType() == Type::Boolean;
        const auto values = boolean ? QStringList() : availableValues(style, *parameter);
        if (!boolean && values.isEmpty())
            continue;
        const auto title = parameter->getTitle();
        result.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), title.isEmpty() ? id : title},
            {QStringLiteral("description"), parameter->getDescription()},
            {QStringLiteral("boolean"), boolean},
            {QStringLiteral("values"), values},
            {QStringLiteral("nightOption"), id == lighting && nightOption
                && nightOption->getDataType() == Type::Boolean}
        });
    }
    std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        const auto a = left.toMap();
        const auto b = right.toMap();
        const int cmp = a.value(QStringLiteral("name")).toString()
            .localeAwareCompare(b.value(QStringLiteral("name")).toString());
        return cmp == 0 ? a.value(QStringLiteral("id")).toString() < b.value(QStringLiteral("id")).toString()
                        : cmp < 0;
    });
    return result;
}

bool MapRenderAttributes::setValue(QVariantMap &settings, const OsmAnd::IMapStyle &style,
                                   const QString &id, const QString &value, bool defaultLighting)
{
    if (id == lightingNight && value.isEmpty()) {
        settings.remove(id);
        return true;
    }
    if (!validValue(style, id, value)
        || (id == lightingNight && !settings.value(lighting, defaultLighting).toBool()))
        return false;
    if (value.isEmpty())
        settings.remove(id);
    else
        settings.insert(id, value);
    if (id == lighting)
        settings.remove(lightingNight);
    return true;
}

void MapRenderAttributes::apply(QHash<QString, QString> &renderSettings, const OsmAnd::IMapStyle &style,
                               const QVariantMap &settings)
{
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        const auto value = it->toString();
        if (it.key() != lightingNight && !value.isEmpty() && validValue(style, it.key(), value))
            renderSettings.insert(it.key(), value);
    }
    if (renderSettings.value(lighting) == QLatin1String("true")
        && validValue(style, lightingNight, settings.value(lightingNight).toString()))
        renderSettings.insert(lightingNight, QStringLiteral("true"));
}
