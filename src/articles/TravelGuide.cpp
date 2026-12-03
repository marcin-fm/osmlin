#include <OsmAndCore/QtExtensions.h>

#include "TravelGuide.h"
#include "desktop/GeoLink.h"
#include "OfflineArticleText.h"
#include "NetworkConnection.h"
#include "tracks/Tracks.h"
#include "WikiArticle.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/BinaryMapObject.h>
#include <OsmAndCore/Data/ObfFile.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfMapSectionInfo.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <QCollator>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QImageReader>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <algorithm>
#include <limits>

namespace {
const auto english = QStringLiteral("en");
const auto description = QStringLiteral("description");
const auto content = QStringLiteral("content");
const auto parentTitle = QStringLiteral("is_part");
const auto routeId = QStringLiteral("route_id");
const auto routeRef = QStringLiteral("ref");
const auto sourceBook = QStringLiteral("book");
const auto bookPaths = QStringLiteral("travel/books");
const auto savedArticles = QStringLiteral("travel/saved");
const auto articleId = QStringLiteral("id");
const auto travelCategory = QStringLiteral("travel");
const auto articleCategory = QStringLiteral("route_article");
const QHash<QString, QStringList> articleCategories{{travelCategory, {articleCategory}}};
constexpr qsizetype maxArticleImageBytes = 8 * 1024 * 1024;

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

bool isWebLink(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http"));
}

bool isSupportedArticleImage(QImageReader &reader)
{
    const auto format = reader.format();
    if (format != "png" && format != "jpeg" && format != "gif" && format != "webp")
        return false;
    const auto size = reader.size();
    return size.width() > 0 && size.height() > 0
        && qint64(size.width()) * size.height() <= 40000000;
}

OsmAnd::AreaI nearbyArea(const OsmAnd::PointI &origin, int radius)
{
    const auto box = OsmAnd::Utilities::boundingBox31FromAreaInMeters(radius, origin);
    const auto clip = [](qint64 value) { return int(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max())); };
    return {clip(box.top()), clip(box.left()), clip(box.bottom()), clip(box.right())};
}

QVariantList findArticles(const QList<QUrl> &books, const QString &query, const QPointF &center,
                          const QString &language, const std::shared_ptr<OsmAnd::SimpleQueryController> &controller,
                          bool exact)
{
    constexpr qsizetype nearbyLimit = 25;
    constexpr qsizetype searchLimit = 60;
    constexpr int nearbyRadius = 500000;
    constexpr int widerRadius = 800000;
    const bool nearby = query.isEmpty();
    const auto origin = QGeoCoordinate(center.y(), center.x()).isValid()
        ? OsmAnd::Utilities::convertLatLonTo31({center.y(), center.x()}) : OsmAnd::PointI{};
    const auto limit = nearby ? nearbyLimit : searchLimit;
    OsmAnd::ObfsCollection collection;
    // Each search owns its readers; closing the page cannot invalidate a worker's OBF handles.
    for (const auto &book : books) {
        const auto path = localBookPath(book);
        if (!path.isEmpty())
            collection.addFile(path);
    }
    const auto data = collection.obtainDataInterface(nullptr, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel,
                                  OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::POI));
    QHash<const OsmAnd::ObfInfo *, QString> paths;
    for (const auto &reader : data->obfReaders)
        paths.insert(reader->obtainInfo().get(), reader->obfFile->filePath);
    struct Candidate {
        std::shared_ptr<const OsmAnd::Amenity> poi;
        QString title;
        QString parent;
        double distance;
        int match;
    };
    const auto searchLanguage = [&](const QString &lang) {
        QList<Candidate> candidates;
        QSet<QString> seen;
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        const auto precedes = [&](const Candidate &a, const Candidate &b) {
            if (nearby && a.distance != b.distance)
                return a.distance < b.distance;
            if (a.match != b.match)
                return a.match < b.match;
            const int titleOrder = collator.compare(a.title, b.title);
            return titleOrder != 0 ? titleOrder < 0 : collator.compare(a.parent, b.parent) < 0;
        };
        const auto visit = [&](const std::shared_ptr<const OsmAnd::Amenity> &poi) {
            const auto title = poi->getName(lang, false);
            if (title.isEmpty())
                return false;
            if (exact && title.compare(query, Qt::CaseInsensitive) != 0)
                return false;
            auto parent = poi->getDecodedValue(parentTitle + QLatin1Char(':') + lang);
            if (lang == english && parent.isEmpty())
                parent = poi->getDecodedValue(parentTitle);
            // Android indexes an article's languages via description:* or is_part:*.
            const auto raw = poi->getDecodedValue(description + QLatin1Char(':') + lang);
            if (parent.isEmpty() && raw.isEmpty()
                && (lang != english || (poi->getDecodedValue(description).isEmpty()
                                      && poi->getDecodedValue(content).isEmpty())))
                return false;
            const auto id = poi->getDecodedValue(routeId);
            if (!id.isEmpty()) {
                if (seen.contains(id))
                    return false;
                seen.insert(id);
            }
            const int match = collator.compare(title, query) == 0 ? 0
                : title.contains(query, Qt::CaseInsensitive) ? 1 : 2;
            Candidate entry{poi, title, parent, OsmAnd::Utilities::distance31(origin, poi->position31), match};
            const auto position = std::lower_bound(candidates.begin(), candidates.end(), entry, precedes);
            if (position != candidates.end() || candidates.size() < limit) {
                candidates.insert(position, std::move(entry));
                if (candidates.size() > limit)
                    candidates.removeLast();
            }
            return false;
        };

        if (nearby) {
            for (const int radius : {nearbyRadius, widerRadius}) {
                if (controller->isAborted())
                    break;
                const auto area = nearbyArea(origin, radius);
                data->loadAmenities(nullptr, &area, nullptr, OsmAnd::InvalidZoomLevel, &articleCategories,
                                    nullptr, visit, controller);
                if (candidates.size() == limit)
                    break;
                // The wider pass includes the first area.
                if (radius == nearbyRadius) {
                    candidates.clear();
                    seen.clear();
                }
            }
        } else {
            data->scanAmenitiesByName(query, nullptr, nullptr, nullptr, nullptr, &articleCategories,
                                      nullptr, visit, controller);
        }

        QVariantList result;
        for (const auto &candidate : candidates) {
            if (controller->isAborted())
                return QVariantList{};
            const auto position = OsmAnd::Utilities::convert31ToLatLon(candidate.poi->position31);
            const QPointF location(position.longitude, position.latitude);
            auto article = TravelGuide::fromTags(candidate.poi->getDecodedValuesHash(), candidate.poi->localizedNames,
                                                  candidate.poi->nativeName, lang, location);
            if (!article.isEmpty() && (!exact || article.value(QStringLiteral("translations")).toMap().contains(lang))) {
                article.insert(sourceBook, paths.value(candidate.poi->obfSection->container.lock().get()));
                result.append(std::move(article));
                if (exact)
                    break;
            }
        }
        return result;
    };
    auto results = searchLanguage(language);
    if (!exact && results.isEmpty() && language != english && !controller->isAborted())
        results = searchLanguage(english);
    return results;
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

QVariantMap TravelGuide::fromTags(const QHash<QString, QString> &tags, const QHash<QString, QString> &names,
                                  const QString &title, const QString &language, const QPointF &location)
{
    QSet<QString> languages;
    for (const auto &key : tags.keys()) {
        const auto kind = key.section(QLatin1Char(':'), 0, 0);
        const auto suffix = key.section(QLatin1Char(':'), 1);
        if (!suffix.isEmpty() && !suffix.contains(QLatin1Char(':'))
            && (kind == description || kind == content || kind == parentTitle))
            languages.insert(suffix);
    }
    if (!tags.value(description).isEmpty() || !tags.value(content).isEmpty())
        languages.insert(english);

    QVariantMap translations;
    for (const auto &lang : std::as_const(languages)) {
        auto body = tagValue(tags, description, lang);
        if (body.isEmpty())
            body = tagValue(tags, content, lang);
        const auto plain = OfflineArticleText::plainText(body);
        const auto links = OfflineArticleText::links(body, QStringLiteral("https://%1.wikivoyage.org/").arg(lang));
        auto images = OfflineArticleText::images(body);
        const auto imageTitle = tags.value(QStringLiteral("image_title")).trimmed();
        if (!imageTitle.isEmpty())
        {
            const auto title = QUrl::fromPercentEncoding(imageTitle.toUtf8()).replace(QLatin1Char(' '), QLatin1Char('_'));
            const auto hash = QCryptographicHash::hash(title.toUtf8(), QCryptographicHash::Md5).toHex();
            const auto encoded = QUrl::toPercentEncoding(title);
            const auto suffix = title.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive) ? QByteArray(".png") : QByteArray();
            const auto url = QByteArray("https://upload.wikimedia.org/wikipedia/commons/thumb/")
                + hash.left(1) + "/" + hash.left(2) + "/" + encoded + "/1280px-" + encoded + suffix;
            images.prepend(QVariantMap{{QStringLiteral("source"), QString::fromLatin1(url)},
                                       {QStringLiteral("alt"), imageTitle}});
        }
        auto name = names.value(lang);
        if (name.isEmpty())
            name = title;
        if (!plain.isEmpty() && !name.isEmpty())
            translations.insert(lang, QVariantMap{{QStringLiteral("title"), name},
                                                  {QStringLiteral("body"), plain},
                                                  {QStringLiteral("sections"), OfflineArticleText::sections(body)},
                                                  {QStringLiteral("links"), links},
                                                  {QStringLiteral("images"), images},
                                                  {QStringLiteral("imageCount"), OfflineArticleText::imageCount(body)
                                                       + (imageTitle.isEmpty() ? 0 : 1)},
                                                  {QStringLiteral("parent"), tagValue(tags, parentTitle, lang)}});
    }
    if (translations.isEmpty())
        return {};
    auto ordered = translations.keys();
    const auto prioritize = [&](const QString &lang) {
        if (ordered.removeOne(lang))
            ordered.prepend(lang);
    };
    prioritize(english);
    prioritize(language);
    const auto translation = translations.value(ordered.constFirst()).toMap();
    auto id = tags.value(routeId);
    if (id.isEmpty())
        id = QStringLiteral("%1@%2,%3").arg(title).arg(location.x(), 0, 'f', 6).arg(location.y(), 0, 'f', 6);
    return {{articleId, id},
            {routeId, tags.value(routeId)},
            {routeRef, tags.value(routeRef)},
            {QStringLiteral("title"), translation.value(QStringLiteral("title"))},
            {QStringLiteral("parent"), translation.value(QStringLiteral("parent"))},
            {QStringLiteral("location"), location},
            {QStringLiteral("languages"), ordered},
            {QStringLiteral("translations"), translations}};
}

TravelGuide::TravelGuide(QSettings &settings, QObject *parent)
    : QObject(parent), m_settings(settings), m_saved(settings.value(savedArticles).toList())
{
    m_imageNetwork = new QNetworkAccessManager(this);
    m_imageCacheDirectory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/article-images");
    for (const auto &path : settings.value(bookPaths).toStringList()) {
        const auto existing = localBookPath(QUrl::fromLocalFile(path));
        if (!existing.isEmpty()) {
            const auto book = QUrl::fromLocalFile(existing);
            if (!m_books.contains(book))
                m_books.append(book);
        }
    }
    m_debounce.setInterval(250);
    m_debounce.setSingleShot(true);
    connect(&m_debounce, &QTimer::timeout, this, &TravelGuide::startSearch);
    connect(&m_worker, &QFutureWatcher<QVariantList>::finished, this, [this] {
        const bool current = !m_controller->isAborted();
        m_controller.reset();
        if (current) {
            m_results = m_worker.result();
            emit resultsChanged();
            setBusy(false);
        }
        if (m_queued && !m_debounce.isActive())
            startSearch();
    });
    connect(&m_linkWorker, &QFutureWatcher<QVariantList>::finished, this, [this] {
        const auto url = std::exchange(m_articleLink, {});
        const auto results = m_linkWorker.result();
        m_linkController.reset();
        auto article = results.value(0).toMap();
        if (article.isEmpty())
            article = savedArticleForLink(url);
        emit articleLinkResolved(url, article);
    });
    connect(&m_trackWorker, &decltype(m_trackWorker)::finished, this, [this] {
        m_articleTrack = m_trackWorker.result();
        m_trackController.reset();
        const auto id = std::exchange(m_trackArticle, {});
        const auto language = std::exchange(m_trackLanguage, {});
        emit articleTrackLoaded(id, language, bool(m_articleTrack));
    });
}

int TravelGuide::imageDownloadPolicy() const
{
    const int value = m_settings.value(QStringLiteral("travel/imageDownloadPolicy"), 2).toInt();
    return value >= 0 && value <= 2 ? value : 2;
}

void TravelGuide::setImageDownloadPolicy(int policy)
{
    if (policy < 0 || policy > 2 || policy == imageDownloadPolicy())
        return;
    m_settings.setValue(QStringLiteral("travel/imageDownloadPolicy"), policy);
    m_failedImages.clear();
    if (policy != 1 && (policy == 0 || !(m_imageWifiConnected ? m_imageWifiConnected() : NetworkConnection::connectedByWifi()))) {
        const auto replies = m_imageRequests.values();
        for (auto *reply : replies)
            reply->abort();
    }
    emit imageDownloadPolicyChanged();
}

void TravelGuide::setImageWifiProvider(std::function<bool()> provider)
{
    m_imageWifiConnected = std::move(provider);
}

void TravelGuide::setImageCacheDirectory(const QString &path)
{
    m_imageCacheDirectory = path;
}

void TravelGuide::setImageFixtureOrigin(const QUrl &origin)
{
    if (origin.scheme() == QLatin1String("http") && origin.host() == QLatin1String("127.0.0.1")
        && origin.port() > 0 && origin.userInfo().isEmpty())
        m_imageFixtureOrigin = origin;
}

QUrl TravelGuide::cachedArticleImage(const QString &source)
{
    if (OfflineArticleText::isEmbeddedImage(source))
        return QUrl(source);
    const QUrl url(source, QUrl::StrictMode);
    const bool wikimedia = url.scheme() == QLatin1String("https")
        && url.host() == QLatin1String("upload.wikimedia.org") && url.port(443) == 443;
    const bool fixture = !m_imageFixtureOrigin.isEmpty() && url.scheme() == m_imageFixtureOrigin.scheme()
        && url.host() == m_imageFixtureOrigin.host() && url.port() == m_imageFixtureOrigin.port();
    if (!url.isValid() || !url.userInfo().isEmpty() || (!wikimedia && !fixture))
        return {};
    const auto key = QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha256).toHex());
    const auto path = QDir(m_imageCacheDirectory).filePath(key);
    QImageReader cached(path);
    if (isSupportedArticleImage(cached))
        return QUrl::fromLocalFile(path);
    if (imageDownloadPolicy() == 0 || (imageDownloadPolicy() == 2
        && !(m_imageWifiConnected ? m_imageWifiConnected() : NetworkConnection::connectedByWifi()))
        || m_imageRequests.contains(source) || m_failedImages.contains(source))
        return {};
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    auto *reply = m_imageNetwork->get(request);
    reply->setReadBufferSize(maxArticleImageBytes + 1);
    m_imageRequests.insert(source, reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, source, path] {
        m_imageRequests.remove(source);
        const auto data = reply->read(maxArticleImageBytes + 1);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300
            && data.size() <= maxArticleImageBytes) {
            QBuffer buffer;
            buffer.setData(data);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer);
            if (isSupportedArticleImage(reader) && QDir().mkpath(m_imageCacheDirectory)) {
                QSaveFile file(path);
                if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size())
                    file.commit();
            }
        }
        QImageReader cachedImage(path);
        if (!isSupportedArticleImage(cachedImage))
            m_failedImages.insert(source);
        reply->deleteLater();
        emit articleImageChanged(source);
    });
    connect(reply, &QIODevice::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > maxArticleImageBytes)
            reply->abort();
    });
    return {};
}

TravelGuide::~TravelGuide()
{
    finishSavedTracks();
    if (m_controller)
        m_controller->abort();
    if (m_linkController)
        m_linkController->abort();
    if (m_trackController)
        m_trackController->abort();
    m_worker.waitForFinished();
    m_linkWorker.waitForFinished();
    m_trackWorker.waitForFinished();
}

QList<QUrl> TravelGuide::books() const { return m_books; }
QVariantList TravelGuide::results() const { return m_results; }
QVariantList TravelGuide::saved() const { return m_saved; }
QString TravelGuide::error() const { return m_error; }
bool TravelGuide::busy() const { return m_busy; }

bool TravelGuide::addBook(const QUrl &file)
{
    const auto path = localBookPath(file);
    if (path.isEmpty()) {
        setError(tr("Choose a readable .travel.obf file."));
        return false;
    }
    const auto url = QUrl::fromLocalFile(path);
    if (m_books.contains(url)) {
        setError({});
        return true;
    }
    OsmAnd::ObfsCollection collection;
    collection.addFile(path);
    const auto data = collection.obtainDataInterface(nullptr, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel,
                                  OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::POI));
    QHash<QString, QStringList> categories;
    data->loadAmenityCategories(&categories);
    if (!categories.value(travelCategory).contains(articleCategory)) {
        setError(tr("This file has no Wikivoyage articles."));
        return false;
    }
    setError({});
    m_books.append(url);
    storeBooks();
    return true;
}

void TravelGuide::removeBook(const QUrl &file)
{
    // Complete snapshots before the caller can remove the underlying file.
    finishSavedTracks();
    if (m_books.removeOne(file))
        storeBooks();
}

void TravelGuide::storeBooks()
{
    QStringList paths;
    for (const auto &book : m_books)
        paths.append(book.toLocalFile());
    m_settings.setValue(bookPaths, paths);
    emit booksChanged();
}

void TravelGuide::search(const QString &query, const QPointF &center)
{
    cancel();
    m_query = query.simplified();
    m_center = center;
    if (!m_results.isEmpty()) {
        m_results.clear();
        emit resultsChanged();
    }
    m_queued = !m_books.isEmpty() && (m_query.size() >= 2
        || (m_query.isEmpty() && QGeoCoordinate(center.y(), center.x()).isValid()));
    setBusy(m_queued);
    if (m_queued)
        m_debounce.start();
}

void TravelGuide::cancel()
{
    m_debounce.stop();
    m_queued = false;
    if (m_controller)
        m_controller->abort();
    setBusy(false);
}

void TravelGuide::startSearch()
{
    if (!m_queued || m_controller)
        return;
    m_queued = false;
    m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto language = QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
    m_worker.setFuture(QtConcurrent::run(findArticles, m_books, m_query, m_center, language, m_controller, false));
}

QVariantMap TravelGuide::linkTarget(const QUrl &url) const
{
    if (url.scheme() == QLatin1String("geo")) {
        const auto link = GeoLink::parse(url.toString(QUrl::FullyEncoded));
        if (link) {
            return {{QStringLiteral("location"), QPointF(link->position.longitude(), link->position.latitude())},
                    {QStringLiteral("label"), link->label},
                    {QStringLiteral("query"), link->query},
                    {QStringLiteral("zoom"), link->zoom}};
        }
    } else if (isWebLink(url)) {
        const auto title = WikiArticle::linkedTitle(url.toString(QUrl::FullyEncoded));
        if (!title.isEmpty())
            return {{QStringLiteral("wikiTitle"), title}};
    }
    return {};
}

QVariantMap TravelGuide::savedArticleForLink(const QUrl &url) const
{
    const auto language = url.host().section(QLatin1Char('.'), 0, 0);
    auto title = url.path().mid(QStringLiteral("/wiki/").size());
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    for (const auto &entry : m_saved) {
        const auto article = entry.toMap();
        const auto translation = article.value(QStringLiteral("translations")).toMap().value(language).toMap();
        if (!translation.isEmpty()
            && translation.value(QStringLiteral("title")).toString().compare(title, Qt::CaseInsensitive) == 0)
            return article;
    }
    return {};
}

void TravelGuide::resolveArticleLink(const QUrl &url)
{
    if (!isWebLink(url)) {
        emit articleLinkResolved({}, {});
        return;
    }

    constexpr QLatin1StringView domain(".wikivoyage.org");
    constexpr QLatin1StringView articlePath("/wiki/");
    const auto host = url.host();
    const auto path = url.path();
    const auto language = host.section(QLatin1Char('.'), 0, 0);
    const bool articleHost = host == language + domain || host == language + QStringLiteral(".m") + domain;
    if (!articleHost || !path.startsWith(articlePath) || path.size() == articlePath.size()) {
        emit articleLinkResolved(url, {});
        return;
    }
    if (m_books.isEmpty()) {
        emit articleLinkResolved(url, savedArticleForLink(url));
        return;
    }
    if (m_linkController) {
        if (url != m_articleLink)
            emit articleLinkResolved(url, {});
        return;
    }

    auto title = path.mid(articlePath.size());
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    m_articleLink = url;
    m_linkController = std::make_shared<OsmAnd::SimpleQueryController>();
    m_linkWorker.setFuture(QtConcurrent::run(findArticles, m_books, title, QPointF{}, language,
                                             m_linkController, true));
}

void TravelGuide::setSaved(const QVariantMap &article, bool saved)
{
    const auto id = article.value(articleId).toString();
    if (id.isEmpty())
        return;
    const auto match = std::find_if(m_saved.begin(), m_saved.end(), [&](const QVariant &entry) {
        return entry.toMap().value(articleId).toString() == id;
    });
    if (saved && match == m_saved.end()) {
        m_saved.prepend(article);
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
    } else if (!saved && match != m_saved.end()) {
        ++m_saveGeneration[id];
        m_saved.erase(match);
    } else
        return;
    m_settings.setValue(savedArticles, m_saved);
    emit savedChanged();
}

void TravelGuide::finishSavedTrack(QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher)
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
        setError(tr("Could not save the article GPX."));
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
        emit savedChanged();
        break;
    }
}

void TravelGuide::finishSavedTracks()
{
    while (!m_savedTrackJobs.isEmpty()) {
        auto *watcher = m_savedTrackJobs.constFirst().watcher;
        watcher->waitForFinished();
        finishSavedTrack(watcher);
    }
}

bool TravelGuide::loadArticleTrack(const QVariantMap &article, const QString &language)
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
            emit articleTrackLoaded(id, language, available);
        });
        return true;
    }
    m_trackArticle = id;
    m_trackLanguage = language;
    m_trackController = std::make_shared<OsmAnd::SimpleQueryController>();
    m_trackWorker.setFuture(QtConcurrent::run(findArticleTrack, book, article, language, m_trackController));
    return true;
}

int TravelGuide::saveArticleTrack(Tracks *tracks, const QString &title)
{
    if (!tracks || !m_articleTrack)
        return -1;
    const auto document = std::exchange(m_articleTrack, {});
    return tracks->saveGeneratedTrack(*document, title);
}

QVariantMap TravelGuide::articleTrackWaypoint(const QPointF &location) const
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

void TravelGuide::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void TravelGuide::setError(QString error)
{
    if (m_error == error)
        return;
    m_error = std::move(error);
    emit errorChanged();
}
