#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "articles/WikiArticle.h"

#include <OsmAndCore/SimpleQueryController.h>
#include <QLocale>
#include <QtConcurrentRun>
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

void MapView::lookupWikipedia(const QPointF &location, const QString &title, const QString &reference)
{
    cancelWikipediaLookup();
    const auto request = m_wikipediaRequest;
    const auto generation = m_generation;
    m_wikipediaController = std::make_shared<OsmAnd::SimpleQueryController>();
    auto *watcher = new QFutureWatcher<WikiArticle::Article>(this);
    m_wikipediaWorkers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, generation] {
        m_wikipediaWorkers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_wikipediaRequest || generation != m_generation)
            return;

        m_wikipediaController.reset();
        const auto article = watcher->result();
        QVariantMap translations;
        for (auto it = article.translations.cbegin(); it != article.translations.cend(); ++it) {
            translations.insert(it.key(), QVariantMap{{QStringLiteral("title"), it->title},
                                                      {QStringLiteral("body"), it->body},
                                                      {QStringLiteral("sections"), it->sections},
                                                      {QStringLiteral("links"), it->links},
                                                      {QStringLiteral("imageCount"), it->imageCount},
                                                      {QStringLiteral("images"), it->images}});
        }
        emit wikipediaLoaded(article.language, translations);
    });
    watcher->setFuture(QtConcurrent::run(WikiArticle::find, m_collection, location, title,
                                       QLocale().name().section(QLatin1Char('_'), 0, 0), reference,
                                       m_wikipediaController));
}

void MapView::cancelWikipediaLookup()
{
    ++m_wikipediaRequest;
    if (m_wikipediaController) {
        m_wikipediaController->abort();
        m_wikipediaController.reset();
    }
}
