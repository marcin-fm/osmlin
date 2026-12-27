#include "map/MapView.h"
#include "articles/WikipediaLookup.h"
#include "map/transit/TransitStopLookup.h"

#include <QFileInfo>

#include <utility>

void MapView::openMaps(const QList<QUrl> &urls)
{
    if (!urls.isEmpty())
        requestMaps(urls, 0);
}

QList<QUrl> MapView::requestedMaps() const
{
    if (m_reportedGeneration == m_generation)
        return m_openedMaps;
    QList<QUrl> maps;
    for (const auto &path : m_files)
        maps.append(QUrl::fromLocalFile(path));
    return maps;
}

void MapView::activateInstalledMap(const QUrl &file)
{
    auto maps = requestedMaps();
    if (!maps.contains(file))
        maps.append(file);
    if (m_reportedGeneration != m_generation)
        requestMaps(maps, m_restoreZoom, m_discardPrevious);
    else
        restoreMaps(maps, m_center, m_zoom);
}

void MapView::deactivateInstalledMap(const QUrl &file)
{
    auto maps = requestedMaps();
    if (maps.removeAll(file) == 0 && !m_openedMaps.contains(file))
        return;

    if (m_reportedGeneration != m_generation) {
        requestMaps(maps, m_restoreZoom, true);
    } else {
        m_restoreCenter = m_center;
        requestMaps(maps, m_zoom, true);
    }
}

void MapView::restoreMaps(const QList<QUrl> &urls, const QPointF &center, float zoom)
{
    m_restoreCenter = center;
    requestMaps(urls, zoom);
}

void MapView::requestMaps(const QList<QUrl> &urls, float restoredZoom, bool discardPrevious)
{
    QStringList files;
    for (const auto &url : urls) {
        if (url.isLocalFile())
            files.append(QFileInfo(url.toLocalFile()).absoluteFilePath());
    }
    if (files.isEmpty() && !urls.isEmpty())
        return;
    files.removeDuplicates();
    m_files = std::move(files);
    m_restoreZoom = restoredZoom;
    m_discardPrevious = discardPrevious;
    clearRuler();
    const bool alreadyLoading = mapsLoading();
    ++m_generation;
    m_wikipediaLookup->invalidate(m_generation);
    m_transitStopLookup->invalidate(m_generation);
    if (!alreadyLoading)
        emit mapsLoadingChanged();
    update();
}
