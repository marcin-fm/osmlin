#pragma once

#include <QList>
#include <QStringList>
#include <QUrl>

namespace MapViewPrivate {

struct TerrainSnapshot {
    QList<QUrl> files;
    int mode = 0;
    int opacity = 100;
    QStringList paletteFiles;
    quint64 paletteRevision = 0;
    int minimumZoom = 4;
    int maximumZoom = 17;
};

class TerrainConfiguration
{
public:
    int mode() const { return m_snapshot.mode; }
    int opacity() const { return m_snapshot.opacity; }
    int minimumZoom() const { return m_snapshot.minimumZoom; }
    int maximumZoom() const { return m_snapshot.maximumZoom; }
    const QList<QUrl> &files() const { return m_snapshot.files; }
    const QStringList &paletteFiles() const { return m_snapshot.paletteFiles; }
    const QString &palette() const { return m_palette; }
    const QString &requestedPalette() const { return m_requestedPalette; }
    int contourZoom() const { return m_contourZoom; }
    bool topographyEnabled() const { return m_topographyEnabled; }

    bool setMode(int mode, bool &hadPalette)
    {
        if (mode < 0 || mode > 3 || mode == m_snapshot.mode)
            return false;
        m_snapshot.mode = mode;
        m_snapshot.opacity = mode == 2 || mode == 3 ? 80 : 100;
        hadPalette = !m_palette.isEmpty() || !m_requestedPalette.isEmpty();
        m_palette.clear();
        m_requestedPalette.clear();
        m_snapshot.paletteFiles.clear();
        return true;
    }

    bool setPalette(const QString &key, const QStringList &files)
    {
        const auto selected = files.isEmpty() ? QString() : key;
        if (selected == m_palette && files == m_snapshot.paletteFiles && key == m_requestedPalette)
            return false;
        m_requestedPalette = key;
        m_palette = selected;
        m_snapshot.paletteFiles = files;
        return true;
    }

    void refreshPalette() { ++m_snapshot.paletteRevision; }
    bool setOpacity(int opacity)
    {
        if (opacity < 0 || opacity > 100 || opacity == m_snapshot.opacity)
            return false;
        m_snapshot.opacity = opacity;
        return true;
    }
    bool setZoomRange(int minimum, int maximum)
    {
        if (minimum < 4 || maximum > 19 || minimum > maximum
            || (minimum == m_snapshot.minimumZoom && maximum == m_snapshot.maximumZoom))
            return false;
        m_snapshot.minimumZoom = minimum;
        m_snapshot.maximumZoom = maximum;
        return true;
    }
    bool setFiles(const QList<QUrl> &files)
    {
        if (m_snapshot.files == files)
            return false;
        m_snapshot.files = files;
        return true;
    }
    bool setContourZoom(int zoom)
    {
        if ((zoom != 0 && (zoom < 11 || zoom > 16)) || m_contourZoom == zoom)
            return false;
        m_contourZoom = zoom;
        return true;
    }
    bool setTopographyEnabled(bool enabled)
    {
        if (m_topographyEnabled == enabled)
            return false;
        m_topographyEnabled = enabled;
        return true;
    }
    TerrainSnapshot rendererSnapshot() const
    {
        auto snapshot = m_snapshot;
        if (!m_topographyEnabled)
            snapshot.mode = 0;
        return snapshot;
    }

private:
    TerrainSnapshot m_snapshot;
    QString m_palette;
    QString m_requestedPalette;
    int m_contourZoom = 0;
    bool m_topographyEnabled = true;
};

}
