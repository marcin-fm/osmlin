#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "articles/WikiArticle.h"

#include <algorithm>
#include <utility>


bool MapView::showWikipedia() const
{
    return m_poiOverlay.showWikipedia();
}

void MapView::setShowWikipedia(bool show)
{
    if (!m_poiOverlay.setShowWikipedia(show))
        return;
    emit showWikipediaChanged();
    update();
}

QStringList MapView::wikipediaLanguages() const
{
    return m_poiOverlay.languages();
}

QVariantList MapView::wikipediaLanguageOptions() const
{
    return WikiArticle::overlayLanguages();
}

void MapView::setWikipediaLanguages(QStringList languages)
{
    if (!m_poiOverlay.setLanguages(std::move(languages)))
        return;
    emit wikipediaLanguagesChanged();
    update();
}

bool MapView::wikipediaEnabled() const
{
    return m_poiOverlay.wikipediaEnabled();
}

void MapView::setWikipediaEnabled(bool enabled)
{
    if (!m_poiOverlay.setWikipediaEnabled(enabled))
        return;
    emit wikipediaEnabledChanged();
    update();
}
