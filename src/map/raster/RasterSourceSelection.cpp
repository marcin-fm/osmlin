#include <OsmAndCore/QtExtensions.h>

#include "RasterSourceSelection.h"
#include "map/open/MapOpenRequests.h"

#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"

#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>

#include <algorithm>

MapView::MapSource RasterSourceSelection::mapSource() const
{
    return m_mapSource;
}

void RasterSourceSelection::setMapSource(MapView::MapSource source)
{
    if (source < MapView::OfflineVector || source > MapView::OnlineRaster
        || (source == MapView::LocalRaster && !m_localRasterSources[MapView::BaseRaster])
        || (source == MapView::OnlineRaster && !m_onlineRasterSources[MapView::BaseRaster]))
        return;
    if (source != MapView::LocalRaster && m_suspendedPluginBaseActive) {
        m_suspendedPluginBaseActive = false;
        m_suspendedPluginRasterIdentities[MapView::BaseRaster] = QUrl();
        emit m_view.suspendedPluginRasterSourcesChanged();
    }
    if (source == m_mapSource)
        return;
    m_mapSource = source;
    if (source == MapView::LocalRaster && !m_view.m_mapAvailable && m_view.m_openRequests->canRestoreRaster()) {
        const auto &raster = m_localRasterSources[MapView::BaseRaster];
        if (raster->initialZoom() > 0)
            m_view.restoreMaps(m_view.openedMaps(), raster->center(), raster->initialZoom());
        else
            m_view.restoreMaps(m_view.openedMaps(), m_view.m_center, m_view.m_zoom > 0 ? m_view.m_zoom : std::max(1, int(raster->getMinZoom())));
    }
    m_view.update();
    emit m_view.mapSourceChanged();
}

QUrl RasterSourceSelection::localRasterSource(MapView::RasterRole role) const
{
    if (role < MapView::BaseRaster || role > MapView::UnderlayRaster || !m_localRasterSources[role])
        return {};
    return m_localRasterIdentities[role];
}

bool RasterSourceSelection::setLocalRasterSource(MapView::RasterRole role, const QUrl &path)
{
    if (role < MapView::BaseRaster || role > MapView::UnderlayRaster)
        return false;
    QString file = path.toLocalFile();
    if (!path.isEmpty() && !path.isLocalFile()) {
        for (const auto &row : pluginRasterSources()) {
            const auto entry = row.toMap();
            if (entry.value(QStringLiteral("url")).toUrl() == path) {
                file = entry.value(QStringLiteral("path")).toString();
                break;
            }
        }
        if (file.isEmpty())
            return false;
    }
    auto source = path.isEmpty() ? nullptr : LocalRasterSource::open(file);
    if (!path.isEmpty() && !source)
        return false;
    if (!m_suspendedPluginRasterIdentities[role].isEmpty()) {
        m_suspendedPluginRasterIdentities[role] = QUrl();
        if (role == MapView::BaseRaster)
            m_suspendedPluginBaseActive = false;
        emit m_view.suspendedPluginRasterSourcesChanged();
    }
    const bool clearOnline = role != MapView::BaseRaster && m_onlineRasterSources[role];
    if (clearOnline) {
        m_onlineRasterSources[role].reset();
        m_onlineRasterNames[role].clear();
    }
    m_localRasterSources[role] = std::move(source);
    m_localRasterIdentities[role] = path;
    if (role == MapView::BaseRaster && path.isEmpty() && m_mapSource == MapView::LocalRaster)
        setMapSource(MapView::OfflineVector);
    m_view.update();
    emit m_view.localRasterSourcesChanged();
    if (clearOnline)
        emit m_view.onlineRasterSourcesChanged();
    return true;
}

QVariantList RasterSourceSelection::pluginRasterSources() const
{
    QVariantList result;
    for (const auto &sources : m_pluginRasterSources)
        result.append(sources);
    return result;
}

QUrl RasterSourceSelection::suspendedPluginRasterSource(MapView::RasterRole role) const
{
    return role >= MapView::BaseRaster && role <= MapView::UnderlayRaster ? m_suspendedPluginRasterIdentities[role] : QUrl();
}

bool RasterSourceSelection::suspendedPluginBaseActive() const
{
    return m_suspendedPluginBaseActive;
}

void RasterSourceSelection::restoreSuspendedPluginRasterSource(MapView::RasterRole role, const QUrl &url, bool baseActive)
{
    if (role < MapView::BaseRaster || role > MapView::UnderlayRaster || url.scheme() != QStringLiteral("plugin-raster"))
        return;
    m_suspendedPluginRasterIdentities[role] = url;
    if (role == MapView::BaseRaster)
        m_suspendedPluginBaseActive = baseActive;
    for (const auto &entry : pluginRasterSources()) {
        if (entry.toMap().value(QStringLiteral("url")).toUrl() == url) {
            if (setLocalRasterSource(role, url) && role == MapView::BaseRaster && baseActive)
                setMapSource(MapView::LocalRaster);
            return;
        }
    }
}

void RasterSourceSelection::setPluginRasterSources(const QString &owner, const QVariantList &sources)
{
    const auto previous = m_pluginRasterSources.take(owner);
    for (const auto &entry : previous) {
        const auto id = entry.toMap().value(QStringLiteral("url")).toUrl();
        for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
            if (m_localRasterIdentities[role] == id) {
                const bool active = role == MapView::BaseRaster && m_mapSource == MapView::LocalRaster;
                setLocalRasterSource(role, {});
                m_suspendedPluginRasterIdentities[role] = id;
                if (active)
                    m_suspendedPluginBaseActive = true;
                emit m_view.suspendedPluginRasterSourcesChanged();
            }
        }
    }
    if (!sources.isEmpty())
        m_pluginRasterSources.insert(owner, sources);
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
        const auto id = m_suspendedPluginRasterIdentities[role];
        if (id.isEmpty())
            continue;
        const bool available = std::any_of(sources.cbegin(), sources.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("url")).toUrl() == id;
        });
        const bool restoreBase = role == MapView::BaseRaster && m_suspendedPluginBaseActive;
        if (available && setLocalRasterSource(role, id) && restoreBase) {
            setMapSource(MapView::LocalRaster);
            m_suspendedPluginBaseActive = false;
        }
    }
}

void RasterSourceSelection::discardMissingPluginRasterSources(const QString &owner)
{
    const auto sources = m_pluginRasterSources.value(owner);
    bool changed = false;
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
        const auto id = m_suspendedPluginRasterIdentities[role];
        if (id.scheme() != QStringLiteral("plugin-raster") || !id.path().startsWith(owner + u'/'))
            continue;
        const bool available = std::any_of(sources.cbegin(), sources.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("url")).toUrl() == id;
        });
        if (!available) {
            m_suspendedPluginRasterIdentities[role] = QUrl();
            if (role == MapView::BaseRaster)
                m_suspendedPluginBaseActive = false;
            changed = true;
        }
    }
    if (changed)
        emit m_view.suspendedPluginRasterSourcesChanged();
}

QString RasterSourceSelection::onlineRasterSource(MapView::RasterRole role) const
{
    return role >= MapView::BaseRaster && role <= MapView::UnderlayRaster ? m_onlineRasterNames[role] : QString();
}

bool RasterSourceSelection::setOnlineRasterSource(MapView::RasterRole role, OnlineRasterSources *catalog, const QString &name)
{
    if (role < MapView::BaseRaster || role > MapView::UnderlayRaster || (!name.isEmpty() && !catalog))
        return false;
    auto source = name.isEmpty() ? nullptr : catalog->provider(name);
    if (!name.isEmpty() && !source)
        return false;
    const bool clearLocal = role != MapView::BaseRaster && source && m_localRasterSources[role];
    if (clearLocal) {
        m_localRasterSources[role].reset();
        m_localRasterIdentities[role] = QUrl();
    }
    if (source && !m_suspendedPluginRasterIdentities[role].isEmpty()) {
        m_suspendedPluginRasterIdentities[role] = QUrl();
        if (role == MapView::BaseRaster)
            m_suspendedPluginBaseActive = false;
        emit m_view.suspendedPluginRasterSourcesChanged();
    }
    m_onlineRasterSources[role] = std::move(source);
    m_onlineRasterNames[role] = name;
    if (role == MapView::BaseRaster && name.isEmpty() && m_mapSource == MapView::OnlineRaster)
        setMapSource(MapView::OfflineVector);
    m_view.update();
    if (clearLocal)
        emit m_view.localRasterSourcesChanged();
    emit m_view.onlineRasterSourcesChanged();
    return true;
}

QString RasterSourceSelection::localTitle(MapView::RasterRole role) const
{
    const auto &source = m_localRasterSources[role];
    return source ? source->title() : QString();
}

QString RasterSourceSelection::onlineTitle(MapView::RasterRole role) const
{
    const auto &source = m_onlineRasterSources[role];
    return source ? source->name : QString();
}
