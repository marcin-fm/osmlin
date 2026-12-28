#include <OsmAndCore/QtExtensions.h>

#include "map/elevation/MapTerrainView.h"
#include "map/elevation/ElevationGeoTiff.h"
#include "map/TerrainPaletteFiles.h"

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
    if (!m_terrain.setPalette(key, files))
        return;
    emit terrainPaletteChanged();
    update();
}

void MapTerrainView::setTerrainOpacity(int opacity)
{
    if (!m_terrain.setOpacity(opacity))
        return;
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
    if (!m_terrain.setZoomRange(minimum, maximum))
        return;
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
        emit terrainChanged();
        update();
    }
    return true;
}
