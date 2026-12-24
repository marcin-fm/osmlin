#include <OsmAndCore/QtExtensions.h>

#include <OsmAndCore/SimpleQueryController.h>

#include "WikipediaLookup.h"

#include <QLocale>
#include <QtConcurrent>

WikipediaLookup::WikipediaLookup(QObject *parent) : QObject(parent) {}

WikipediaLookup::~WikipediaLookup()
{
    cancel();
    waitForFinished();
}

void WikipediaLookup::waitForFinished()
{
    for (auto *watcher : std::as_const(m_workers))
        watcher->waitForFinished();
}

void WikipediaLookup::setMapSnapshot(
    uint mapGeneration, const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    m_mapGeneration = mapGeneration;
    m_collection = collection;
}

void WikipediaLookup::invalidate(uint mapGeneration)
{
    m_mapGeneration = mapGeneration;
    cancel();
}

void WikipediaLookup::lookup(const QPointF &location, const QString &title, const QString &reference)
{
    cancel();
    const auto collection = m_collection;
    const auto mapGeneration = m_mapGeneration;
    const auto request = m_request;
    m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    auto *watcher = new QFutureWatcher<WikiArticle::Article>(this);
    m_workers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, mapGeneration] {
        m_workers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_request || mapGeneration != m_mapGeneration)
            return;

        m_controller.reset();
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
        emit loaded(article.language, translations);
    });
    watcher->setFuture(QtConcurrent::run(WikiArticle::find, collection, location, title,
                                         QLocale().name().section(QLatin1Char('_'), 0, 0), reference,
                                         m_controller));
}

void WikipediaLookup::cancel()
{
    ++m_request;
    abortActiveRequest();
}

void WikipediaLookup::abortActiveRequest()
{
    if (!m_controller)
        return;
    m_controller->abort();
    m_controller.reset();
}
