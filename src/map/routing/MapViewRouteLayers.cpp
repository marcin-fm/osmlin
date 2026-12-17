#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "routing/RouteLayers.h"

#include <OsmAndCore/Map/IMapStyle.h>

QVariantList MapView::routeLayerChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::choices(*style) : QVariantList{};
}

QVariantList MapView::routeClassChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::classChoices(*style) : QVariantList{};
}

bool MapView::setRouteClassEnabled(const QString &id, bool enabled)
{
    const auto style = resolvedStyle();
    if (!style || !id.startsWith(QLatin1String(".route.")) || !style->getSymbolClass(id))
        return false;
    auto layers = m_routeLayers;
    if (!layers.setClassEnabled(id, enabled))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

void MapView::restoreRouteLayers(const QVariantMap &settings)
{
    setRouteLayers(RouteLayers::fromSettings(settings));
}

void MapView::setRouteLayers(const RouteLayers &layers)
{
    if (m_routeLayers == layers)
        return;
    m_routeLayers = layers;
    emit routeLayerSettingsChanged();
    update();
}

bool MapView::setRouteLayerEnabled(const QString &id, bool enabled)
{
    auto layers = m_routeLayers;
    if (enabled) {
        const auto style = resolvedStyle();
        if (!style || !layers.setEnabled(id, true, style.get()))
            return false;
    } else if (!layers.setEnabled(id, false)) {
        return false;
    }
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

bool MapView::setRouteLayerOption(const QString &id, const QString &value)
{
    auto layers = m_routeLayers;
    if (!layers.setOption(id, value))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}
