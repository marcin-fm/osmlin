#include "map/MapView.h"
#include "map/open/MapOpenRequests.h"
#include "articles/WikipediaLookup.h"
#include "map/transit/TransitStopLookup.h"

void MapView::openMaps(const QList<QUrl> &urls)
{
    if (!urls.isEmpty())
        requestMaps(urls, 0);
}

bool MapView::mapsLoading() const
{
    return m_openRequests->loading();
}

void MapView::activateInstalledMap(const QUrl &file)
{
    if (m_openRequests->prepareInstalledChange(file, MapOpenRequests::Change::Activate,
                                               m_openedMaps, m_center, m_zoom))
        startMapLoad();
}

void MapView::deactivateInstalledMap(const QUrl &file)
{
    if (m_openRequests->prepareInstalledChange(file, MapOpenRequests::Change::Deactivate,
                                               m_openedMaps, m_center, m_zoom))
        startMapLoad();
}

void MapView::restoreMaps(const QList<QUrl> &urls, const QPointF &center, float zoom)
{
    if (m_openRequests->prepareRestore(urls, center, zoom))
        startMapLoad();
}

void MapView::requestMaps(const QList<QUrl> &urls, float restoredZoom, bool discardPrevious)
{
    if (m_openRequests->prepare(urls, restoredZoom, discardPrevious))
        startMapLoad();
}

void MapView::startMapLoad()
{
    clearRuler();
    const bool startedLoading = m_openRequests->start();
    m_wikipediaLookup->invalidate(m_openRequests->generation());
    m_transitStopLookup->invalidate(m_openRequests->generation());
    if (startedLoading)
        emit mapsLoadingChanged();
    update();
}
