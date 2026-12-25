#include <OsmAndCore/QtExtensions.h>
#include "ArticleTracks.h"
#include "OfflineArticleText.h"
#include "tracks/Tracks.h"
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/BinaryMapObject.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfMapSectionInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QSettings>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace {
const auto english = QStringLiteral("en");
const auto description = QStringLiteral("description");
const auto routeId = QStringLiteral("route_id");
const auto routeRef = QStringLiteral("ref");
const auto sourceBook = QStringLiteral("book");
const auto savedArticles = QStringLiteral("travel/saved");
const auto articleId = QStringLiteral("id");
const auto travelCategory = QStringLiteral("travel");
QString localBookPath(const QUrl &url)
{
    if (!url.isLocalFile())
        return {};
    const QFileInfo file(url.toLocalFile());
    if (!file.isFile() || !file.isReadable()
        || !file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
        return {};
    return file.canonicalFilePath();
}

QString tagValue(const QHash<QString, QString> &tags, const QString &tag, const QString &language)
{
    auto value = tags.value(tag + QLatin1Char(':') + language);
    if (value.isEmpty() && language == english)
        value = tags.value(tag);
    return value;
}


std::shared_ptr<OsmAnd::GpxDocument> findArticleTrack(
    const QString &book, const QVariantMap &article, const QString &language,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    const auto id = article.value(routeId).toString();
    const auto ref = article.value(routeRef).toString();
    const auto title = article.value(QStringLiteral("translations")).toMap().value(language)
                           .toMap().value(QStringLiteral("title")).toString();
    OsmAnd::ObfsCollection collection;
    collection.addFile(book);
    const auto data = collection.obtainDataInterface();
    auto document = std::make_shared<OsmAnd::GpxDocument>();

    if (!id.isEmpty()) {
        const auto trackPoint = QStringLiteral("route_track_point");
        const QHash<QString, QStringList> categories{
            {travelCategory, {QStringLiteral("route_article_point"), trackPoint}}};
        const auto languageTag = QStringLiteral("lang:") + language;
        const auto visit = [&](const std::shared_ptr<const OsmAnd::Amenity> &poi) {
            if (poi->getDecodedValue(routeId) != id
                || poi->getDecodedValue(QStringLiteral("osmand_change")) == QStringLiteral("delete"))
                return false;
            bool isTrackPoint = false;
            for (const auto &category : poi->getDecodedCategories())
                isTrackPoint |= category.category == travelCategory && category.subcategory == trackPoint;
            if (!isTrackPoint && poi->getDecodedValue(languageTag) != QStringLiteral("yes"))
                return false;
            auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            waypoint->position = OsmAnd::Utilities::convert31ToLatLon(poi->position31);
            waypoint->name = poi->getName(language, false);
            waypoint->description = OfflineArticleText::plainText(
                tagValue(poi->getDecodedValuesHash(), description, language));
            document->points.append(std::move(waypoint));
            return false;
        };
        data->loadAmenities(nullptr, nullptr, nullptr, OsmAnd::InvalidZoomLevel, &categories,
                            nullptr, visit, controller);
    }

    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    track->name = title;
    QSet<quint64> seen;
    for (const auto &reader : data->obfReaders) {
        for (const auto &section : reader->obtainInfo()->mapSections) {
            if (section->levels.isEmpty() || controller->isAborted())
                continue;
            const auto highest = *std::max_element(section->levels.cbegin(), section->levels.cend(),
                [](const auto &a, const auto &b) { return a->maxZoom < b->maxZoom; });
            QList<std::shared_ptr<const OsmAnd::BinaryMapObject>> objects;
            data->loadBinaryMapObjects(&objects, nullptr, nullptr, highest->maxZoom, &highest->area31,
                                       nullptr, nullptr, nullptr, controller);
            for (const auto &object : objects) {
                if (controller->isAborted())
                    return {};
                if (object->isArea || object->points31.size() < 2 || object->isDeleted())
                    continue;
                const bool idMatches = !id.isEmpty()
                    && object->getResolvedAttribute(QStringRef(&routeId)) == id;
                const bool refMatches = !ref.isEmpty()
                    && object->getResolvedAttribute(QStringRef(&routeRef)) == ref;
                const bool titleMatches = !title.isEmpty()
                    && (object->getName(language, false) == title || object->getName({}, false) == title);
                // Wikivoyage lines are identified by two of route ID, reference, and title.
                if (!(idMatches && (refMatches || titleMatches)) && !(refMatches && titleMatches))
                    continue;
                if (seen.contains(object->id.id))
                    continue;
                seen.insert(object->id.id);
                auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
                for (const auto &point : object->points31) {
                    auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
                    waypoint->position = OsmAnd::Utilities::convert31ToLatLon(point);
                    segment->points.append(std::move(waypoint));
                }
                track->segments.append(std::move(segment));
            }
        }
    }
    if (controller->isAborted())
        return {};
    if (!track->segments.isEmpty())
        document->tracks.append(std::move(track));
    return document->points.isEmpty() && document->tracks.isEmpty() ? nullptr : document;
}
}

ArticleTracks::ArticleTracks(QSettings &settings, QList<QUrl> &books, QVariantList &saved,
                             std::function<void()> savedChanged, std::function<void(QString)> error,
                             std::function<void(QString, QString, bool)> loaded, QObject *parent)
    : QObject(parent), m_settings(settings), m_books(books), m_saved(saved),
      m_savedChanged(std::move(savedChanged)), m_error(std::move(error)), m_loaded(std::move(loaded))
{
    connect(&m_trackWorker, &decltype(m_trackWorker)::finished, this, [this] {
        m_articleTrack = m_trackWorker.result();
        m_trackController.reset();
        const auto id = std::exchange(m_trackArticle, {});
        const auto language = std::exchange(m_trackLanguage, {});
        m_loaded(id, language, bool(m_articleTrack));
    });
}

void ArticleTracks::snapshot(const QVariantMap &article, const QString &id)
{
    const auto generation = ++m_saveGeneration[id];
    const auto book = localBookPath(QUrl::fromLocalFile(article.value(sourceBook).toString()));
    if (!book.isEmpty() && m_books.contains(QUrl::fromLocalFile(book))) {
        for (const auto &language : article.value(QStringLiteral("languages")).toStringList()) {
            auto *watcher = new QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>>(this);
            m_savedTrackJobs.append({watcher, id, language, generation});
            connect(watcher, &decltype(m_trackWorker)::finished, this, [this, watcher] {
                finishSavedTrack(watcher);
            });
            auto controller = std::make_shared<OsmAnd::SimpleQueryController>();
            watcher->setFuture(QtConcurrent::run(findArticleTrack, book, article, language, controller));
        }
    }
}

void ArticleTracks::invalidate(const QString &id) { ++m_saveGeneration[id]; }
void ArticleTracks::abortActive() { if (m_trackController) m_trackController->abort(); }
void ArticleTracks::waitForActive() { m_trackWorker.waitForFinished(); }

void ArticleTracks::finishSavedTrack(QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher)
{
    const auto it = std::find_if(m_savedTrackJobs.begin(), m_savedTrackJobs.end(),
                                 [watcher](const SavedTrackJob &job) { return job.watcher == watcher; });
    if (it == m_savedTrackJobs.end())
        return;
    const auto job = *it;
    m_savedTrackJobs.erase(it);
    const auto document = watcher->result();
    watcher->deleteLater();
    if (!document || m_saveGeneration.value(job.id) != job.generation)
        return;
    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly)
        || !document->saveTo(buffer, QString(), QStringLiteral("osmlin"))) {
        m_error(QCoreApplication::translate("TravelGuide", "Could not save the article GPX."));
        return;
    }
    for (auto &entry : m_saved) {
        auto stored = entry.toMap();
        if (stored.value(articleId).toString() != job.id)
            continue;
        auto tracks = stored.value(QStringLiteral("savedTracks")).toMap();
        tracks.insert(job.language, data);
        stored.insert(QStringLiteral("savedTracks"), tracks);
        entry = stored;
        m_settings.setValue(savedArticles, m_saved);
        m_savedChanged();
        break;
    }
}

void ArticleTracks::finishSavedTracks()
{
    while (!m_savedTrackJobs.isEmpty()) {
        auto *watcher = m_savedTrackJobs.constFirst().watcher;
        watcher->waitForFinished();
        finishSavedTrack(watcher);
    }
}

bool ArticleTracks::loadArticleTrack(const QVariantMap &article, const QString &language)
{
    const auto book = localBookPath(QUrl::fromLocalFile(article.value(sourceBook).toString()));
    const auto id = article.value(articleId).toString();
    if (m_trackController || id.isEmpty()
        || !article.value(QStringLiteral("translations")).toMap().contains(language))
        return false;

    m_articleTrack.reset();
    if (book.isEmpty() || !m_books.contains(QUrl::fromLocalFile(book))) {
        QByteArray data;
        for (const auto &entry : m_saved) {
            const auto stored = entry.toMap();
            if (stored.value(articleId).toString() == id) {
                data = stored.value(QStringLiteral("savedTracks")).toMap().value(language).toByteArray();
                break;
            }
        }
        QBuffer buffer(&data);
        if (buffer.open(QIODevice::ReadOnly) && !data.isEmpty())
            m_articleTrack = OsmAnd::GpxDocument::loadFrom(buffer);
        const bool available = bool(m_articleTrack);
        QTimer::singleShot(0, this, [this, id, language, available] {
            m_loaded(id, language, available);
        });
        return true;
    }
    m_trackArticle = id;
    m_trackLanguage = language;
    m_trackController = std::make_shared<OsmAnd::SimpleQueryController>();
    m_trackWorker.setFuture(QtConcurrent::run(findArticleTrack, book, article, language, m_trackController));
    return true;
}

int ArticleTracks::saveArticleTrack(Tracks *tracks, const QString &title)
{
    if (!tracks || !m_articleTrack)
        return -1;
    const auto document = std::exchange(m_articleTrack, {});
    return tracks->saveGeneratedTrack(*document, title);
}

QVariantMap ArticleTracks::articleTrackWaypoint(const QPointF &location) const
{
    if (!m_articleTrack)
        return {};
    const QGeoCoordinate target(location.y(), location.x());
    if (!target.isValid())
        return {};
    // Android associates geo links with the first GPX waypoint within 3 metres.
    for (const auto &point : m_articleTrack->points) {
        if (!point)
            continue;
        const QGeoCoordinate position(point->position.latitude, point->position.longitude);
        if (position.isValid() && position.distanceTo(target) < 3.0)
            return {{QStringLiteral("location"), QPointF(position.longitude(), position.latitude())},
                    {QStringLiteral("label"), point->name},
                    {QStringLiteral("query"), QString()},
                    {QStringLiteral("zoom"), -1}};
    }
    return {};
}
