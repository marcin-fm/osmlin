#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "map/elevation/ElevationGeoTiff.h"
#include "map/TerrainPaletteFiles.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {
QStringList terrainPalettePrefixes(MapView::TerrainMode mode)
{
    switch (mode) {
    case MapView::Hillshade:
        return {QStringLiteral("hillshade_main_"), QStringLiteral("hillshade_color_")};
    case MapView::Slope:
        return {QStringLiteral("slope_")};
    case MapView::Altitude:
        return {QStringLiteral("height_")};
    case MapView::NoTerrain:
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

void MapView::setContourZoom(int zoom)
{
    if ((zoom != 0 && (zoom < 11 || zoom > 16)) || m_contourZoom == zoom)
        return;
    m_contourZoom = zoom;
    emit contourZoomChanged();
    update();
}

void MapView::setTopographyEnabled(bool enabled)
{
    if (m_topographyEnabled == enabled)
        return;
    m_topographyEnabled = enabled;
    update();
    emit topographyEnabledChanged();
}

void MapView::setTerrainMode(TerrainMode mode)
{
    if (mode < NoTerrain || mode > Altitude || mode == m_terrainMode)
        return;
    m_terrainMode = mode;
    m_terrainOpacity = mode == Slope || mode == Altitude ? 80 : 100;
    const bool hadPalette = !m_terrainPalette.isEmpty() || !m_requestedTerrainPalette.isEmpty();
    m_terrainPalette.clear();
    m_requestedTerrainPalette.clear();
    m_terrainPaletteFiles.clear();
    emit terrainModeChanged();
    emit terrainChanged();
    emit terrainPalettesChanged();
    if (hadPalette && m_terrainPalette.isEmpty())
        emit terrainPaletteChanged();
    update();
}

QVariantList MapView::terrainPalettes() const
{
    const auto prefixes = terrainPalettePrefixes(m_terrainMode);
    if (prefixes.isEmpty())
        return {};
    QVariantList palettes{QVariantMap{
        {QStringLiteral("key"), QString()},
        {QStringLiteral("name"), tr("Default")}}};
    palettes.append(TerrainPaletteFiles::catalog(terrainPaletteDirectory(), prefixes, m_terrainMode == Altitude));
    return palettes;
}

void MapView::refreshTerrainPalettes()
{
    setTerrainPalette(m_requestedTerrainPalette);
    // Files can change in place without their paths or selected key changing.
    ++m_terrainPaletteRevision;
    emit terrainPalettesChanged();
    update();
}

QString MapView::terrainPaletteText(bool secondary) const
{
    return TerrainPaletteFiles::read(m_terrainPaletteFiles, secondary);
}

bool MapView::saveTerrainPaletteText(const QString &text, bool secondary)
{
    if (!TerrainPaletteFiles::write(m_terrainPaletteFiles, secondary, text))
        return false;
    refreshTerrainPalettes();
    return true;
}

void MapView::setTerrainPalette(const QString &key)
{
    const auto prefixes = terrainPalettePrefixes(m_terrainMode);
    const auto files = TerrainPaletteFiles::files(terrainPaletteDirectory(), prefixes, key, m_terrainMode == Altitude);
    const auto selected = files.isEmpty() ? QString() : key;
    if (selected == m_terrainPalette && files == m_terrainPaletteFiles && key == m_requestedTerrainPalette)
        return;
    m_requestedTerrainPalette = key;
    m_terrainPalette = selected;
    m_terrainPaletteFiles = files;
    emit terrainPaletteChanged();
    update();
}

void MapView::setTerrainOpacity(int opacity)
{
    if (opacity < 0 || opacity > 100 || opacity == m_terrainOpacity)
        return;
    m_terrainOpacity = opacity;
    emit terrainChanged();
    update();
}

void MapView::setTerrainMinimumZoom(int zoom)
{
    setTerrainZoomRange(zoom, m_terrainMaximumZoom);
}

void MapView::setTerrainMaximumZoom(int zoom)
{
    setTerrainZoomRange(m_terrainMinimumZoom, zoom);
}

void MapView::setTerrainZoomRange(int minimum, int maximum)
{
    if (minimum < TerrainMinimumZoom || maximum > TerrainMaximumZoom || minimum > maximum
        || (minimum == m_terrainMinimumZoom && maximum == m_terrainMaximumZoom))
        return;
    m_terrainMinimumZoom = minimum;
    m_terrainMaximumZoom = maximum;
    emit terrainZoomRangeChanged();
    update();
}

bool MapView::setTerrainFiles(const QList<QUrl> &files)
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
    if (m_terrainFiles != validated) {
        m_terrainFiles = validated;
        emit terrainChanged();
        update();
    }
    return true;
}
