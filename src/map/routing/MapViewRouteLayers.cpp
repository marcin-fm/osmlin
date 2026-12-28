#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "routing/rendering/RouteLayers.h"

#include <OsmAndCore/Map/IMapStyle.h>

QVariantList MapAppearanceView::routeLayerChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::choices(*style) : QVariantList{};
}

QVariantList MapAppearanceView::routeClassChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::classChoices(*style) : QVariantList{};
}

bool MapAppearanceView::setRouteClassEnabled(const QString &id, bool enabled)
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

void MapAppearanceView::restoreRouteLayers(const QVariantMap &settings)
{
    setRouteLayers(RouteLayers::fromSettings(settings));
}

void MapAppearanceView::setRouteLayers(const RouteLayers &layers)
{
    if (m_routeLayers == layers)
        return;
    m_routeLayers = layers;
    emit routeLayerSettingsChanged();
    update();
}

bool MapAppearanceView::setRouteLayerEnabled(const QString &id, bool enabled)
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

bool MapAppearanceView::setRouteLayerOption(const QString &id, const QString &value)
{
    auto layers = m_routeLayers;
    if (!layers.setOption(id, value))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

bool MapView::followTrack(int row, int segment, int route)
{
    return !followSavedTrack(row, segment, route).isEmpty();
}

QString MapView::followSavedTrack(int row, int segment, int route)
{
    quint64 revision = 0;
    const auto fix = m_location ? m_location->fix() : QGeoPositionInfo();
    if (!m_routePlanner.followTrack(m_tracks, row, segment, route, fix, &revision))
        return {};
    return QString::number(revision);
}

bool MapView::showTrack(int row, const QString &selection)
{
    const QPointer<MapView> self(this);
    const auto tracks = m_tracks;
    const auto current = [&] {
        return self && tracks && self->m_tracks == tracks
            && (selection.isEmpty() || self->m_routePlanner.isCurrentTrackSelection(selection));
    };
    if (!self || (!selection.isEmpty() && !current()))
        return false;
    self->m_navigationCamera->stopFollowingTimer();
    if (!current())
        return false;
    const auto identity = tracks->entryIdentity(row);
    const auto bounds = tracks->bounds(row);
    if (identity.isEmpty() || !bounds.isValid())
        return false;
    const bool shown = tracks->setShown(row, true);
    const auto available = [&] {
        return current() && (row = tracks->rowForIdentity(identity)) >= 0
            && (selection.isEmpty() || (shown && tracks->isShown(row) && tracks->bounds(row).isValid()));
    };
    if (!available())
        return false;
    if (self->m_location)
        self->m_location->unlink();
    if (!available())
        return false;
    self->m_inputs.append(Input{Input::FitBounds, {}, 0, 0,
                               selection.isEmpty() ? bounds : tracks->bounds(row)});
    self->update();
    return shown;
}
