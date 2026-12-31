#include <OsmAndCore/QtExtensions.h>

#include "map/elevation/MapTerrainView.h"
#include "map/elevation/ElevationGeoTiff.h"
#include "map/TerrainPaletteFiles.h"
#include "map/MapSession.h"
#include "settings/ApplicationProfiles.h"
#include <QScopedValueRollback>
#include <limits>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {
QStringList terrainPalettePrefixes(MapTerrainView::TerrainMode mode)
{
    switch (mode) {
    case MapTerrainView::Hillshade:
        return {QStringLiteral("hillshade_main_"), QStringLiteral("hillshade_color_")};
    case MapTerrainView::Slope:
        return {QStringLiteral("slope_")};
    case MapTerrainView::Altitude:
        return {QStringLiteral("height_")};
    case MapTerrainView::NoTerrain:
        return {};
    }
    return {};
}

QDir terrainPaletteDirectory()
{
    return QDir(QSettings().value(QStringLiteral("storage/data"),
                                  QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).toString()
        + QStringLiteral("/color-palette"));
}

}

MapTerrainView::Appearance MapTerrainView::appearance() const
{
    return {terrainOpacity(), terrainMinimumZoom(), terrainMaximumZoom(), requestedTerrainPalette()};
}

void MapTerrainView::commitAppearance(const Appearance &before)
{
    // Never persist from a public notify signal: an earlier observer may have
    // already switched profiles by the time the signal reaches the session.
    if (m_session && !m_preview && !m_finishing)
        m_session->saveAppearance(before);
}

int MapTerrainView::beginTerrainPreview()
{
    if (m_preview || m_finishing || terrainMode() == NoTerrain || (m_session && !m_session->terrainReady()))
        return 0;
    m_original = appearance();
    if (m_nextToken == std::numeric_limits<int>::max())
        return 0;
    m_preview = ++m_nextToken;
    return m_preview;
}

bool MapTerrainView::terrainPreviewActive(int token) const
{
    return token && token == m_preview && !m_finishing && (!m_session || m_session->terrainReady());
}

bool MapTerrainView::terrainPreviewForProfile(int token, QObject *profiles) const
{
    return profiles && m_session && m_session->m_profiles == profiles && terrainPreviewActive(token);
}

void MapTerrainView::invalidateTerrainPreview()
{
    ++m_terrainRevision;
    if (m_preview) {
        m_preview = 0;
        const QScopedValueRollback guard(m_finishing, true);
        emit terrainPreviewInvalidated();
    }
}

bool MapTerrainView::finishTerrainPreview(int token, bool apply)
{
    if (!terrainPreviewActive(token))
        return false;
    const QScopedValueRollback guard(m_finishing, true);
    m_preview = 0;
    if (apply) {
        if (m_session)
            m_session->saveAppearance(m_original);
        return true;
    }
    const auto revision = m_terrainRevision;
    const auto current = [this, revision] {
        return revision == m_terrainRevision && (!m_session || m_session->terrainReady());
    };
    setTerrainPalette(m_original.palette);
    if (!current())
        return false;
    setTerrainOpacity(m_original.opacity);
    if (!current())
        return false;
    setTerrainZoomRange(m_original.minimum, m_original.maximum);
    return current();
}

void MapTerrainView::setContourZoom(int zoom)
{
    if (!m_terrain.setContourZoom(zoom))
        return;
    emit contourZoomChanged();
    update();
}

void MapTerrainView::setTopographyEnabled(bool enabled)
{
    if (!m_terrain.setTopographyEnabled(enabled))
        return;
    update();
    emit topographyEnabledChanged();
}

void MapTerrainView::setTerrainMode(TerrainMode mode)
{
    bool hadPalette = false;
    if (!m_terrain.setMode(mode, hadPalette))
        return;
    if (m_session)
        m_session->changeTerrainMode();
    else
        invalidateTerrainPreview();
    emit terrainModeChanged();
    emit terrainChanged();
    emit terrainPalettesChanged();
    if (hadPalette && m_terrain.palette().isEmpty())
        emit terrainPaletteChanged();
    update();
}

QVariantList MapTerrainView::terrainPalettes() const
{
    const auto prefixes = terrainPalettePrefixes(terrainMode());
    if (prefixes.isEmpty())
        return {};
    QVariantList palettes{QVariantMap{
        {QStringLiteral("key"), QString()},
        {QStringLiteral("name"), QCoreApplication::translate("MapView", "Default")}}};
    palettes.append(TerrainPaletteFiles::catalog(terrainPaletteDirectory(), prefixes, terrainMode() == Altitude));
    return palettes;
}

void MapTerrainView::refreshTerrainPalettes()
{
    setTerrainPalette(m_terrain.requestedPalette());
    // Files can change in place without their paths or selected key changing.
    m_terrain.refreshPalette();
    emit terrainPalettesChanged();
    update();
}

QString MapTerrainView::terrainPaletteText(bool secondary) const
{
    return TerrainPaletteFiles::read(m_terrain.paletteFiles(), secondary);
}

bool MapTerrainView::saveTerrainPaletteText(const QString &text, bool secondary)
{
    if (!TerrainPaletteFiles::write(m_terrain.paletteFiles(), secondary, text))
        return false;
    refreshTerrainPalettes();
    return true;
}

void MapTerrainView::setTerrainPalette(const QString &key)
{
    const auto prefixes = terrainPalettePrefixes(terrainMode());
    const auto files = TerrainPaletteFiles::files(terrainPaletteDirectory(), prefixes, key, terrainMode() == Altitude);
    const auto before = appearance();
    if (!m_terrain.setPalette(key, files))
        return;
    commitAppearance(before);
    emit terrainPaletteChanged();
    update();
}

void MapTerrainView::setTerrainOpacity(int opacity)
{
    const auto before = appearance();
    if (!m_terrain.setOpacity(opacity))
        return;
    commitAppearance(before);
    emit terrainChanged();
    update();
}

void MapTerrainView::setTerrainMinimumZoom(int zoom)
{
    setTerrainZoomRange(zoom, terrainMaximumZoom());
}

void MapTerrainView::setTerrainMaximumZoom(int zoom)
{
    setTerrainZoomRange(terrainMinimumZoom(), zoom);
}

void MapTerrainView::setTerrainZoomRange(int minimum, int maximum)
{
    const auto before = appearance();
    if (!m_terrain.setZoomRange(minimum, maximum))
        return;
    commitAppearance(before);
    emit terrainZoomRangeChanged();
    update();
}

bool MapTerrainView::setTerrainFiles(const QList<QUrl> &files)
{
    QList<QUrl> validated;
    for (const auto &url : files) {
        const QFileInfo file(url.toLocalFile());
        if (!url.isLocalFile() || !file.isFile() || !file.isReadable()
            || !ElevationGeoTiff::isElevationGeoTiff(file.absoluteFilePath()))
            return false;
        const auto local = QUrl::fromLocalFile(file.canonicalFilePath());
        if (!validated.contains(local))
            validated.append(local);
    }
    if (m_terrain.setFiles(validated)) {
        if (m_session)
            m_session->saveTerrainFiles();
        emit terrainChanged();
        update();
    }
    return true;
}
