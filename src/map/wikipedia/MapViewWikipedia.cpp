#include <OsmAndCore/QtExtensions.h>

#include "map/appearance/MapAppearanceView.h"
#include "articles/WikiArticle.h"

#include <algorithm>
#include <utility>


bool MapAppearanceView::showWikipedia() const
{
    return m_poiOverlay.showWikipedia();
}

void MapAppearanceView::setShowWikipedia(bool show)
{
    if (!m_poiOverlay.setShowWikipedia(show))
        return;
    emit showWikipediaChanged();
    update();
}

QStringList MapAppearanceView::wikipediaLanguages() const
{
    return m_poiOverlay.languages();
}

QVariantList MapAppearanceView::wikipediaLanguageOptions() const
{
    return WikiArticle::overlayLanguages();
}

void MapAppearanceView::setWikipediaLanguages(QStringList languages)
{
    if (!m_poiOverlay.setLanguages(std::move(languages)))
        return;
    emit wikipediaLanguagesChanged();
    update();
}

bool MapAppearanceView::wikipediaEnabled() const
{
    return m_poiOverlay.wikipediaEnabled();
}

void MapAppearanceView::setWikipediaEnabled(bool enabled)
{
    if (!m_poiOverlay.setWikipediaEnabled(enabled))
        return;
    emit wikipediaEnabledChanged();
    update();
}
