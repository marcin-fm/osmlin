#include "MapSession.h"
#include "settings/ApplicationProfiles.h"
#include "offline-maps/MapCatalog.h"
#include "MapView.h"

#include <QFileInfo>
#include <QScopedValueRollback>
#include <QSettings>

#include <cmath>

namespace {
// Resolve the active key at signal delivery, including during a profile switch.
struct AppearanceKey {
    const ApplicationProfiles *profiles;
    QString operator()() const
    {
        return QStringLiteral("map/appearance/") + (profiles ? profiles->active() : QStringLiteral("default")) + u'/';
    }
};

// Initial restore precedes the write connection. Profile changes run the same
// restore in registration order, with the session as the connection lifetime.
template<typename Restore>
void bindProfile(MapSession *session, const ApplicationProfiles *profiles, Restore restore)
{
    restore();
    if (profiles)
        QObject::connect(profiles, &ApplicationProfiles::activeChanged, session, restore);
}
}

MapSession::MapSession(MapView &map, QSettings &settings, const ApplicationProfiles *profiles,
                       OnlineRasterSources *onlineRasterSources)
    : m_map(map), m_settings(settings),
      m_orientationProfile(profiles ? profiles->active() : QStringLiteral("default"))
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(350);
    connect(&m_map, &MapView::viewportChanged, &m_saveTimer, qOverload<>(&QTimer::start));
    connect(&m_map, &MapView::openedMapsChanged, this, [this] {
        for (const auto &url : m_map.openedMaps()) {
            const auto openedPath = QFileInfo(url.toLocalFile()).absoluteFilePath();
            m_unavailableMaps.removeIf([&openedPath](const QString &path) {
                return QFileInfo(path).absoluteFilePath() == openedPath;
            });
        }
        m_saveTimer.start();
    });
    connect(&m_saveTimer, &QTimer::timeout, this, &MapSession::save);
    bindAppearance(profiles);
    bindGridAndGestures(profiles);
    bindOrientation(profiles);
    bindRasterSources(profiles, onlineRasterSources);
    bindRendering(profiles);
    bindTerrain(profiles);
    bindPointsOfInterest(profiles);
}

void MapSession::bindAppearance(const ApplicationProfiles *profiles)
{
    const AppearanceKey appearanceKey{profiles};
    const auto restoreDownloadedRegions = [this, appearanceKey] {
        m_map.setShowDownloadedRegions(m_settings.value(
            appearanceKey() + QStringLiteral("showDownloadedRegions"), true).toBool());
    };
    bindProfile(this, profiles, restoreDownloadedRegions);
    connect(&m_map, &MapView::showDownloadedRegionsChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("showDownloadedRegions"),
                            m_map.showDownloadedRegions());
    });
    const auto restoreRadius = [this, appearanceKey] {
        bool ok = false;
        const auto option = m_settings.value(appearanceKey() + QStringLiteral("locationRadiusVisibility"), 3).toInt(&ok);
        m_map.setLocationRadiusVisibility(ok && option >= 0 && option <= 3 ? option : 3);
    };
    bindProfile(this, profiles, restoreRadius);
    connect(&m_map, &MapView::locationRadiusVisibilityChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("locationRadiusVisibility"), m_map.locationRadiusVisibility());
    });
    const auto restoreViewAngle = [this, appearanceKey] {
        bool ok = false;
        const auto option = m_settings.value(appearanceKey() + QStringLiteral("viewAngleVisibility"), 1).toInt(&ok);
        m_map.setViewAngleVisibility(ok && option >= 0 && option <= 3 ? option : 1);
    };
    bindProfile(this, profiles, restoreViewAngle);
    connect(&m_map, &MapView::viewAngleVisibilityChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("viewAngleVisibility"), m_map.viewAngleVisibility());
    });
    const auto restorePalette = [this, appearanceKey, profiles] {
        m_map.endMapModePreview();
        const auto profile = profiles ? profiles->active() : QStringLiteral("default");
        const auto defaultPalette = profile == QLatin1String("car") || profile == QLatin1String("bicycle")
            ? MapView::Automatic : MapView::Day;
        const auto legacy = m_settings.value(QStringLiteral("map/palette"), int(defaultPalette));
        bool valid;
        const auto mode = m_settings.value(appearanceKey() + QStringLiteral("palette"), legacy).toInt(&valid);
        m_map.setPalette(valid && mode >= MapView::Day && mode <= MapView::LightSensor
            ? MapView::Palette(mode) : defaultPalette);
    };
    bindProfile(this, profiles, restorePalette);
    connect(&m_map, &MapView::paletteChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("palette"), int(m_map.palette()));
    });
    const auto restoreAppearance = [this, appearanceKey, profiles] {
        m_map.endMapAppearancePreview();
        const auto key = appearanceKey();
        const auto profile = profiles ? profiles->active() : QStringLiteral("default");
        const auto defaultStyle = profile == QLatin1String("boat") ? QStringLiteral("nautical")
            : profile == QLatin1String("ski") ? QStringLiteral("skimap") : QStringLiteral("default");
        if (!m_map.setMapAppearance(m_settings.value(key + QStringLiteral("style"), defaultStyle).toString(),
                                     m_settings.value(key + QStringLiteral("magnifier"), 100).toInt(),
                                     m_settings.value(key + QStringLiteral("textScale"), 100).toInt()))
            m_map.setMapAppearance(defaultStyle, 100, 100);
    };
    bindProfile(this, profiles, restoreAppearance);
    connect(&m_map, &MapView::mapAppearanceChanged, this, [this, appearanceKey] {
        const auto key = appearanceKey();
        m_settings.setValue(key + QStringLiteral("style"), m_map.mapStyle());
        m_settings.setValue(key + QStringLiteral("magnifier"), m_map.mapMagnifier());
        m_settings.setValue(key + QStringLiteral("textScale"), m_map.mapTextScale());
    });
    const auto restoreLabels = [this, profiles] {
        bool configured = false;
        const auto labels = MapLabelPreferences::load(
            m_settings, profiles ? profiles->active() : QStringLiteral("default"), configured);
        m_map.restoreMapLabelPreferences(labels, configured);
    };
    bindProfile(this, profiles, restoreLabels);
    connect(&m_map, &MapView::mapLabelPreferencesApplied, this, [this, profiles] {
        MapLabelPreferences{m_map.mapLabelLanguage(), m_map.transliterateMapLabels(), m_map.showLocalMapLabels()}
            .save(m_settings, profiles ? profiles->active() : QStringLiteral("default"));
    });
    const auto restoreRouteLayers = [this, appearanceKey] {
        m_map.restoreRouteLayers(m_settings.value(appearanceKey() + QStringLiteral("routeLayers")).toMap());
    };
    bindProfile(this, profiles, restoreRouteLayers);
    connect(&m_map, &MapView::routeLayerSettingsApplied, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("routeLayers"), m_map.routeLayerSettings());
    });
}

void MapSession::bindGridAndGestures(const ApplicationProfiles *profiles)
{
    const AppearanceKey appearanceKey{profiles};
    const auto gridKey = [profiles] {
        return QStringLiteral("map/coordinateGrid/") + (profiles ? profiles->active() : QStringLiteral("default")) + u'/';
    };
    const auto restoreGrid = [this, gridKey] {
        const auto key = gridKey();
        const QColor defaultColor(26, 0, 204);
        if (!m_map.setCoordinateGrid(m_settings.value(key + QStringLiteral("enabled"), false).toBool(),
                                     m_settings.value(key + QStringLiteral("format"), QStringLiteral("builtin:ddd")).toString(),
                                     m_settings.value(key + QStringLiteral("minZoom"), 0).toInt(),
                                     m_settings.value(key + QStringLiteral("maxZoom"), 22).toInt(),
                                     m_settings.value(key + QStringLiteral("centered"), false).toBool(),
                                     m_settings.value(key + QStringLiteral("dayColor"), defaultColor).value<QColor>(),
                                     m_settings.value(key + QStringLiteral("nightColor"), defaultColor).value<QColor>())) {
            m_map.setCoordinateGrid(false, QStringLiteral("builtin:ddd"), 0, 22, false, defaultColor, defaultColor);
        }
    };
    bindProfile(this, profiles, restoreGrid);
    connect(&m_map, &MapView::coordinateGridChanged, this, [this, gridKey] {
        const auto key = gridKey();
        m_settings.setValue(key + QStringLiteral("enabled"), m_map.coordinateGridEnabled());
        m_settings.setValue(key + QStringLiteral("format"), m_map.coordinateGridFormat());
        m_settings.setValue(key + QStringLiteral("minZoom"), m_map.coordinateGridMinimum());
        m_settings.setValue(key + QStringLiteral("maxZoom"), m_map.coordinateGridMaximum());
        m_settings.setValue(key + QStringLiteral("centered"), m_map.coordinateGridCentered());
        m_settings.setValue(key + QStringLiteral("dayColor"), m_map.coordinateGridDayColor());
        m_settings.setValue(key + QStringLiteral("nightColor"), m_map.coordinateGridNightColor());
    });
    const auto restoreRuler = [this, appearanceKey] {
        const auto key = appearanceKey();
        const bool enabled = m_settings.value(key + QStringLiteral("distanceByTap"), false).toBool();
        const bool large = m_settings.value(key + QStringLiteral("distanceByTapLarge"), false).toBool();
        m_map.clearRuler();
        m_map.setDistanceByTap(enabled);
        m_map.setDistanceByTapLarge(large);
    };
    bindProfile(this, profiles, restoreRuler);
    connect(&m_map, &MapView::distanceByTapSettingsChanged, this, [this, appearanceKey] {
        const auto key = appearanceKey();
        m_settings.setValue(key + QStringLiteral("distanceByTap"), m_map.distanceByTap());
        m_settings.setValue(key + QStringLiteral("distanceByTapLarge"), m_map.distanceByTapLarge());
    });
    const auto restoreTilt = [this, appearanceKey] {
        const auto key = appearanceKey();
        m_map.restoreTilt(m_settings.value(key + QStringLiteral("elevation"), 90).toFloat(),
                          m_settings.value(key + QStringLiteral("preferredTilt"), 90).toFloat());
    };
    bindProfile(this, profiles, restoreTilt);
    connect(&m_map, &MapView::tiltPreferenceChanged, this, [this, appearanceKey] {
        const auto key = appearanceKey();
        m_settings.setValue(key + QStringLiteral("elevation"), m_map.elevation());
        m_settings.setValue(key + QStringLiteral("preferredTilt"), m_map.preferredTilt());
    });
}

void MapSession::bindOrientation(const ApplicationProfiles *profiles)
{
    const auto browseOrientation = QStringLiteral("map/orientationByProfile/default/");
    if (!m_settings.contains(browseOrientation + QStringLiteral("mode"))
        && m_settings.contains(QStringLiteral("map/orientation"))) {
        m_settings.setValue(browseOrientation + QStringLiteral("mode"), m_settings.value(QStringLiteral("map/orientation")));
        m_settings.setValue(browseOrientation + QStringLiteral("last"), m_settings.value(QStringLiteral("map/azimuth")));
        m_settings.setValue(browseOrientation + QStringLiteral("manual"), m_settings.value(QStringLiteral("map/manualAzimuth")));
    }
    restoreOrientation();
    connect(&m_map, &MapView::orientationChanged, this, &MapSession::saveOrientation);
    if (profiles) {
        connect(profiles, &ApplicationProfiles::activeChanged, this, [this, profiles] {
            saveOrientation();
            m_orientationProfile = profiles->active();
            restoreOrientation();
        });
    }
}

void MapSession::bindRasterSources(const ApplicationProfiles *profiles, OnlineRasterSources *onlineRasterSources)
{
    const AppearanceKey appearanceKey{profiles};
    const auto rasterSourceKeys = std::array{
        QStringLiteral("map/localBaseSource"),
        QStringLiteral("map/localOverlaySource"),
        QStringLiteral("map/localUnderlaySource")
    };
    const auto onlineSourceKeys = std::array{
        QStringLiteral("map/onlineBaseSource"),
        QStringLiteral("map/onlineOverlaySource"),
        QStringLiteral("map/onlineUnderlaySource")
    };
    const auto suspendedKeys = std::array{
        QStringLiteral("map/suspendedPluginBase"),
        QStringLiteral("map/suspendedPluginOverlay"),
        QStringLiteral("map/suspendedPluginUnderlay")
    };
    connect(&m_map, &MapView::suspendedPluginRasterSourcesChanged, this, [this, suspendedKeys] {
        for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster})
            m_settings.setValue(suspendedKeys[role], m_map.suspendedPluginRasterSource(role).toString());
        m_settings.setValue(QStringLiteral("map/suspendedPluginBaseActive"), m_map.suspendedPluginBaseActive());
    });
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
        const auto name = m_settings.value(onlineSourceKeys[role]).toString();
        const auto path = m_settings.value(rasterSourceKeys[role]).toString();
        if (!path.isEmpty())
            m_map.setLocalRasterSource(role, path.startsWith(QStringLiteral("plugin-raster:"))
                ? QUrl(path) : QUrl::fromLocalFile(path));
        if (onlineRasterSources && !name.isEmpty())
            m_map.setOnlineRasterSource(role, onlineRasterSources, name);
    }
    std::array<QString, 3> localSources;
    std::array<QString, 3> onlineSources;
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
        const auto url = m_map.localRasterSource(role);
        localSources[role] = url.isLocalFile() ? url.toLocalFile() : url.toString();
        onlineSources[role] = m_map.onlineRasterSource(role);
    }
    connect(&m_map, &MapView::localRasterSourcesChanged, this, [this, rasterSourceKeys, localSources]() mutable {
        for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
            const auto url = m_map.localRasterSource(role);
            const auto source = url.isLocalFile() ? url.toLocalFile() : url.toString();
            if (source != localSources[role]) {
                localSources[role] = source;
                m_settings.setValue(rasterSourceKeys[role], source);
            }
        }
    });
    connect(&m_map, &MapView::onlineRasterSourcesChanged, this, [this, onlineSourceKeys, onlineSources]() mutable {
        for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
            const auto source = m_map.onlineRasterSource(role);
            if (source != onlineSources[role]) {
                onlineSources[role] = source;
                m_settings.setValue(onlineSourceKeys[role], source);
            }
        }
    });
    m_map.setMapSource(MapView::MapSource(
        m_settings.value(QStringLiteral("map/source"), MapView::OfflineVector).toInt()));
    connect(&m_map, &MapView::mapSourceChanged, this, [this] {
        m_settings.setValue(QStringLiteral("map/source"), int(m_map.mapSource()));
    });
    const auto suspendedBaseActive = m_settings.value(QStringLiteral("map/suspendedPluginBaseActive"), false).toBool();
    std::array<QUrl, 3> savedSuspended;
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster})
        savedSuspended[role] = QUrl(m_settings.value(suspendedKeys[role]).toString());
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster})
        if (!savedSuspended[role].isEmpty())
            m_map.restoreSuspendedPluginRasterSource(role, savedSuspended[role], suspendedBaseActive);
    for (auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster})
        m_settings.setValue(suspendedKeys[role], m_map.suspendedPluginRasterSource(role).toString());
    m_settings.setValue(QStringLiteral("map/suspendedPluginBaseActive"), m_map.suspendedPluginBaseActive());
    m_map.setRasterOverlay(m_settings.value(QStringLiteral("map/rasterOverlay"), false).toBool());
    m_map.setRasterUnderlay(m_settings.value(QStringLiteral("map/rasterUnderlay"), false).toBool());
    const auto restoreRasterOpacity = [this, appearanceKey] {
        const QScopedValueRollback restoring(m_restoringRasterOpacity, true);
        const auto key = appearanceKey();
        m_map.setOverlayOpacity(m_settings.value(key + QStringLiteral("overlayOpacity"),
            m_settings.value(QStringLiteral("map/overlayOpacity"), 100)).toInt());
        m_map.setVectorOpacity(m_settings.value(key + QStringLiteral("vectorOpacity"),
            m_settings.value(QStringLiteral("map/vectorOpacity"), 255)).toInt());
    };
    bindProfile(this, profiles, restoreRasterOpacity);
    m_map.setUnderlayPolygons(m_settings.value(QStringLiteral("map/underlayPolygons"), false).toBool());
    connect(&m_map, &MapView::rasterLayersChanged, this, [this, appearanceKey, profiles] {
        m_settings.setValue(QStringLiteral("map/rasterOverlay"), m_map.rasterOverlay());
        m_settings.setValue(QStringLiteral("map/rasterUnderlay"), m_map.rasterUnderlay());
        if (!m_restoringRasterOpacity) {
            m_settings.setValue(appearanceKey() + QStringLiteral("overlayOpacity"), m_map.overlayOpacity());
            m_settings.setValue(appearanceKey() + QStringLiteral("vectorOpacity"), m_map.vectorOpacity());
            if (!profiles) {
                m_settings.setValue(QStringLiteral("map/overlayOpacity"), m_map.overlayOpacity());
                m_settings.setValue(QStringLiteral("map/vectorOpacity"), m_map.vectorOpacity());
            }
        }
        m_settings.setValue(QStringLiteral("map/underlayPolygons"), m_map.underlayPolygons());
    });
}

void MapSession::bindRendering(const ApplicationProfiles *profiles)
{
    const AppearanceKey appearanceKey{profiles};
    m_map.setRenderOptions(m_settings.value(QStringLiteral("map/renderOptions")).toStringList());
    connect(&m_map, &MapView::renderOptionsChanged, this, [this] {
        m_settings.setValue(QStringLiteral("map/renderOptions"), m_map.renderOptions());
    });
    const auto restoreRenderAttributes = [this, appearanceKey] {
        m_map.restoreRenderAttributes(m_settings.value(appearanceKey() + QStringLiteral("renderAttributes")).toMap());
    };
    bindProfile(this, profiles, restoreRenderAttributes);
    connect(&m_map, &MapView::renderAttributesApplied, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("renderAttributes"), m_map.renderAttributeOverrides());
    });
    m_map.setContourZoom(m_settings.value(QStringLiteral("map/contourZoom"), 0).toInt());
    connect(&m_map, &MapView::contourZoomChanged, this, [this] {
        m_settings.setValue(QStringLiteral("map/contourZoom"), m_map.contourZoom());
    });
}

void MapSession::bindTerrain(const ApplicationProfiles *profiles)
{
    QList<QUrl> terrainFiles;
    for (const auto &path : m_settings.value(QStringLiteral("map/terrainFiles")).toStringList())
        if (QFileInfo(path).isReadable())
            terrainFiles.append(QUrl::fromLocalFile(path));
    m_map.setTerrainFiles(terrainFiles);
    m_map.setTerrainMode(MapView::TerrainMode(m_settings.value(QStringLiteral("map/terrainMode"), MapView::NoTerrain).toInt()));
    m_profiles = profiles;
    m_map.m_session = this;
    if (profiles)
        connect(profiles, &ApplicationProfiles::activeChanged, this, &MapSession::restoreTerrain);
    restoreTerrain();
}

bool MapSession::terrainReady() const
{
    return !m_restoringTerrain && m_terrainMode == m_map.terrainMode()
        && (!m_profiles || (m_profiles->activeGeneration() == m_terrainGeneration
                            && m_profiles->active() == m_terrainOwner));
}

void MapSession::changeTerrainMode()
{
    m_settings.setValue(QStringLiteral("map/terrainMode"), int(m_map.terrainMode()));
    restoreTerrain();
}

void MapSession::saveTerrainFiles()
{
    QStringList paths;
    for (const auto &url : m_map.terrainFiles())
        paths.append(url.toLocalFile());
    m_settings.setValue(QStringLiteral("map/terrainFiles"), paths);
}

void MapSession::saveAppearance(const MapTerrainView::Appearance &before)
{
    if (!terrainReady() || m_terrainMode == MapView::NoTerrain)
        return;
    const auto prefix = AppearanceKey{m_profiles}();
    const auto after = m_map.appearance();
    if (before.opacity != after.opacity)
        m_settings.setValue(prefix + QStringLiteral("terrainOpacity/%1").arg(m_terrainMode), after.opacity);
    if (before.palette != after.palette)
        m_settings.setValue(prefix + QStringLiteral("terrainPalette/%1").arg(m_terrainMode), after.palette);
    if (before.minimum != after.minimum || before.maximum != after.maximum) {
        // A corrupt pair restores both defaults. Repair any stale companion
        // endpoint without materializing a missing, implicit default.
        const auto zoom = prefix + QStringLiteral("terrainZoom/%1/").arg(m_terrainMode);
        const auto saveEndpoint = [&](const QString &key, int value, int fallback) {
            if (m_settings.value(key, fallback).toInt() != value)
                m_settings.setValue(key, value);
        };
        saveEndpoint(zoom + QStringLiteral("minimum"), after.minimum, MapView::TerrainMinimumZoom);
        saveEndpoint(zoom + QStringLiteral("maximum"), after.maximum, MapView::TerrainDefaultMaximumZoom);
    }
}

void MapSession::restoreTerrain()
{
    if (terrainReady())
        return; // A nested activeChanged may already have restored the current generation.
    const QScopedValueRollback restoring(m_restoringTerrain, true);
    const auto generation = m_profiles ? m_profiles->activeGeneration() : 0;
    const auto mode = m_map.terrainMode();
    const auto prefix = AppearanceKey{m_profiles}();
    const auto revision = m_map.m_terrainRevision + 1;
    const auto current = [&] {
        return revision == m_map.m_terrainRevision && mode == m_map.terrainMode()
            && (!m_profiles || generation == m_profiles->activeGeneration());
    };
    m_map.invalidateTerrainPreview();
    if (!current())
        return;
    const auto opacityKey = prefix + QStringLiteral("terrainOpacity/%1").arg(int(mode));
    if (mode != MapView::NoTerrain && !m_settings.value(QStringLiteral("map/terrainOpacityMigrated"), false).toBool()
        && m_settings.contains(QStringLiteral("map/terrainOpacity"))) {
        if (!m_settings.contains(opacityKey))
            m_settings.setValue(opacityKey, m_settings.value(QStringLiteral("map/terrainOpacity")));
        m_settings.setValue(QStringLiteral("map/terrainOpacityMigrated"), true);
    }
    const int fallback = mode == MapView::Slope || mode == MapView::Altitude ? 80 : 100;
    bool valid = false;
    const int opacity = m_settings.value(opacityKey, fallback).toInt(&valid);
    m_map.setTerrainOpacity(valid && opacity >= 0 && opacity <= 100 ? opacity : fallback);
    if (!current())
        return;
    const auto zoom = prefix + QStringLiteral("terrainZoom/%1/").arg(int(mode));
    const int minimum = m_settings.value(zoom + QStringLiteral("minimum"), MapView::TerrainMinimumZoom).toInt();
    const int maximum = m_settings.value(zoom + QStringLiteral("maximum"), MapView::TerrainDefaultMaximumZoom).toInt();
    if (minimum < MapView::TerrainMinimumZoom || maximum > MapView::TerrainMaximumZoom || minimum > maximum)
        m_map.setTerrainZoomRange(MapView::TerrainMinimumZoom, MapView::TerrainDefaultMaximumZoom);
    else
        m_map.setTerrainZoomRange(minimum, maximum);
    if (!current())
        return;
    m_map.setTerrainPalette(m_settings.value(prefix + QStringLiteral("terrainPalette/%1").arg(int(mode))).toString());
    if (!current())
        return;
    m_terrainOwner = m_profiles ? m_profiles->active() : QStringLiteral("default");
    m_terrainGeneration = generation;
    m_terrainMode = mode;
}

void MapSession::bindPointsOfInterest(const ApplicationProfiles *profiles)
{
    const AppearanceKey appearanceKey{profiles};
    m_map.setPoiCategories(m_settings.value(QStringLiteral("map/poiCategories")).toStringList());
    connect(&m_map, &MapView::poiCategoriesChanged, this, [this] {
        m_settings.setValue(QStringLiteral("map/poiCategories"), m_map.poiCategories());
    });
    const auto restorePoiFilters = [this, appearanceKey] {
        m_map.setPoiFilters(m_settings.value(appearanceKey() + QStringLiteral("poiFilters")).toStringList());
        m_map.setShowPoiLabels(m_settings.value(appearanceKey() + QStringLiteral("showPoiLabels"), false).toBool());
        m_map.setShowTransport(m_settings.value(appearanceKey() + QStringLiteral("showTransport"), true).toBool());
    };
    bindProfile(this, profiles, restorePoiFilters);
    connect(&m_map, &MapView::poiFiltersChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("poiFilters"), m_map.poiFilters());
    });
    connect(&m_map, &MapView::showPoiLabelsChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("showPoiLabels"), m_map.showPoiLabels());
    });
    connect(&m_map, &MapView::showTransportChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("showTransport"), m_map.showTransport());
    });
    const auto restoreWikipedia = [this, appearanceKey] {
        m_map.setShowWikipedia(m_settings.value(appearanceKey() + QStringLiteral("showWikipedia")).toBool());
        m_map.setWikipediaLanguages(m_settings.value(appearanceKey() + QStringLiteral("wikipediaLanguages")).toStringList());
    };
    bindProfile(this, profiles, restoreWikipedia);
    connect(&m_map, &MapView::showWikipediaChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("showWikipedia"), m_map.showWikipedia());
    });
    connect(&m_map, &MapView::wikipediaLanguagesChanged, this, [this, appearanceKey] {
        m_settings.setValue(appearanceKey() + QStringLiteral("wikipediaLanguages"), m_map.wikipediaLanguages());
    });
}

MapSession::~MapSession()
{
    if (m_map.m_session == this) {
        m_map.m_session = nullptr;
        m_map.invalidateTerrainPreview();
    }
    if (m_saveTimer.isActive())
        save();
    else
        saveOrientation();
}

void MapSession::restoreOrientation()
{
    const auto key = QStringLiteral("map/orientationByProfile/") + m_orientationProfile + u'/';
    const bool usesBearing = m_orientationProfile == QStringLiteral("car")
        || m_orientationProfile == QStringLiteral("bicycle") || m_orientationProfile == QStringLiteral("pedestrian");
    const int mode = m_settings.value(key + QStringLiteral("mode"),
                                      usesBearing ? MapView::MovementDirection : MapView::ManualRotation).toInt();
    m_map.restoreOrientation(MapView::Orientation(mode), m_settings.value(key + QStringLiteral("last")).toFloat(),
                             m_settings.value(key + QStringLiteral("manual")).toFloat());
}

void MapSession::saveOrientation()
{
    const auto key = QStringLiteral("map/orientationByProfile/") + m_orientationProfile + u'/';
    m_settings.setValue(key + QStringLiteral("mode"), int(m_map.orientation()));
    m_settings.setValue(key + QStringLiteral("last"), m_map.targetAzimuth());
    m_settings.setValue(key + QStringLiteral("manual"), m_map.manualAzimuth());
}

void MapSession::restore(const QList<QUrl> &installed)
{
    auto paths = m_settings.value(QStringLiteral("map/files")).toStringList();
    paths.removeIf([](const QString &path) {
        return !MapCatalog::livePatchRegion(QFileInfo(path).fileName()).isEmpty();
    });
    QList<QUrl> maps;
    m_unavailableMaps.clear();
    for (const auto &path : paths) {
        const QFileInfo file(path);
        if (file.isFile() && file.isReadable())
            maps.append(QUrl::fromLocalFile(path));
        else if (!m_unavailableMaps.contains(path))
            m_unavailableMaps.append(path);
    }

    const bool savedCoverageAvailable = maps.size() == paths.size();
    for (const auto &file : installed) {
        if (!maps.contains(file))
            maps.append(file);
    }
    const bool raster = m_map.mapSource() != MapView::OfflineVector || m_map.rasterUnderlay();
    if (maps.isEmpty() && !raster)
        return;

    const auto position = m_settings.value(QStringLiteral("map/center"));
    const auto center = position.toPointF();
    const float zoom = m_settings.value(QStringLiteral("map/zoom")).toFloat();
    if (position.isValid() && std::abs(center.x()) <= 180 && std::abs(center.y()) <= 85.05113
        && zoom >= 1 && zoom <= 31 && (savedCoverageAvailable || raster)) {
        m_map.restoreMaps(maps, center, zoom);
    } else {
        m_map.openMaps(maps);
    }
}

void MapSession::save()
{
    saveOrientation();
    QStringList paths;
    for (const auto &map : m_map.openedMaps()) {
        const auto path = map.toLocalFile();
        if (MapCatalog::livePatchRegion(QFileInfo(path).fileName()).isEmpty())
            paths.append(path);
    }
    for (const auto &path : m_unavailableMaps)
        if (!paths.contains(path))
            paths.append(path);
    m_settings.setValue(QStringLiteral("map/files"), paths);
    if (m_map.zoom() <= 0)
        return;
    m_settings.setValue(QStringLiteral("map/center"), m_map.center());
    m_settings.setValue(QStringLiteral("map/zoom"), m_map.zoom());
}
