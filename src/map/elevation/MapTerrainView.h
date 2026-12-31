#pragma once

#include "TerrainConfiguration.h"
#include "map/poi/MapSelectionSignals.h"
#include <QtQmlIntegration>
#include <QVariantList>

class MapViewRenderer;
class MapSession;

// Owns the terrain-facing API on the same Qt Quick item as MapView.
class MapTerrainView : public MapSelectionSignals
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int contourZoom READ contourZoom WRITE setContourZoom NOTIFY contourZoomChanged FINAL)
    Q_PROPERTY(TerrainMode terrainMode READ terrainMode WRITE setTerrainMode NOTIFY terrainChanged FINAL)
    Q_PROPERTY(QVariantList terrainPalettes READ terrainPalettes NOTIFY terrainPalettesChanged FINAL)
    Q_PROPERTY(QString terrainPalette READ terrainPalette WRITE setTerrainPalette NOTIFY terrainPaletteChanged FINAL)
    Q_PROPERTY(QString requestedTerrainPalette READ requestedTerrainPalette NOTIFY terrainPaletteChanged FINAL)
    Q_PROPERTY(QList<QUrl> terrainFiles READ terrainFiles NOTIFY terrainChanged FINAL)
    Q_PROPERTY(int terrainOpacity READ terrainOpacity WRITE setTerrainOpacity NOTIFY terrainChanged FINAL)
    Q_PROPERTY(int terrainMinimumZoom READ terrainMinimumZoom WRITE setTerrainMinimumZoom NOTIFY terrainZoomRangeChanged FINAL)
    Q_PROPERTY(int terrainMaximumZoom READ terrainMaximumZoom WRITE setTerrainMaximumZoom NOTIFY terrainZoomRangeChanged FINAL)
    Q_PROPERTY(bool topographyEnabled READ topographyEnabled WRITE setTopographyEnabled NOTIFY topographyEnabledChanged FINAL)
public:
    explicit MapTerrainView(QQuickItem *parent = nullptr) : MapSelectionSignals(parent) {}
    enum TerrainMode { NoTerrain, Hillshade, Slope, Altitude };
    Q_ENUM(TerrainMode)
    int contourZoom() const { return m_terrain.contourZoom(); }
    void setContourZoom(int zoom);
    TerrainMode terrainMode() const { return TerrainMode(m_terrain.mode()); }
    void setTerrainMode(TerrainMode mode);
    QVariantList terrainPalettes() const;
    Q_INVOKABLE void refreshTerrainPalettes();
    Q_INVOKABLE QString terrainPaletteText(bool secondary = false) const;
    Q_INVOKABLE bool saveTerrainPaletteText(const QString &text, bool secondary = false);
    QString terrainPalette() const { return m_terrain.palette(); }
    QString requestedTerrainPalette() const { return m_terrain.requestedPalette(); }
    void setTerrainPalette(const QString &key);
    QList<QUrl> terrainFiles() const { return m_terrain.files(); }
    int terrainOpacity() const { return m_terrain.opacity(); }
    int terrainMinimumZoom() const { return m_terrain.minimumZoom(); }
    int terrainMaximumZoom() const { return m_terrain.maximumZoom(); }
    static constexpr int TerrainMinimumZoom = 4;
    static constexpr int TerrainMaximumZoom = 19;
    static constexpr int TerrainDefaultMaximumZoom = 17;
    bool topographyEnabled() const { return m_terrain.topographyEnabled(); }
    void setTopographyEnabled(bool enabled);
    void setTerrainOpacity(int opacity);
    void setTerrainMinimumZoom(int zoom);
    void setTerrainMaximumZoom(int zoom);
    Q_INVOKABLE void setTerrainZoomRange(int minimum, int maximum);
    Q_INVOKABLE bool setTerrainFiles(const QList<QUrl> &files);
    Q_INVOKABLE int beginTerrainPreview();
    Q_INVOKABLE bool terrainPreviewActive(int token) const;
    Q_INVOKABLE bool terrainPreviewForProfile(int token, QObject *profiles) const;
    Q_INVOKABLE bool finishTerrainPreview(int token, bool apply);
signals:
    void terrainPreviewInvalidated();
    void contourZoomChanged();
    void terrainChanged();
    void terrainModeChanged();
    void terrainPaletteChanged();
    void terrainPalettesChanged();
    void terrainZoomRangeChanged();
    void topographyEnabledChanged();
private:
    friend class MapViewRenderer;
    friend class MapSession;
    struct Appearance {
        int opacity, minimum, maximum;
        QString palette;
    };
    Appearance appearance() const;
    void commitAppearance(const Appearance &before);
    void invalidateTerrainPreview();
    MapSession *m_session = nullptr;
    Appearance m_original{};
    int m_nextToken = 0;
    int m_preview = 0;
    bool m_finishing = false;
    quint64 m_terrainRevision = 0;
    MapViewPrivate::TerrainConfiguration m_terrain;
};
