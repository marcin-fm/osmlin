#include "StreetImageryLayer.h"

#include "settings/ApplicationProfiles.h"

#include <QNetworkReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

namespace {

std::optional<StreetImagery::Picture> sequencePicture(const QJsonObject &obj,
                                                       StreetImageryLayer::Provider source,
                                                       const QString &sequenceId)
{
    const auto props = source == StreetImageryLayer::PanoramaxProvider ? obj.value(QStringLiteral("properties")).toObject() : obj;
    const auto coords = obj.value(QStringLiteral("geometry")).toObject().value(QStringLiteral("coordinates")).toArray();
    const auto sequence = obj.value(source == StreetImageryLayer::PanoramaxProvider ? QStringLiteral("collection") : QStringLiteral("sequence")).toString();
    if (sequence != sequenceId || coords.size() < 2
        || !coords.at(0).isDouble() || !coords.at(1).isDouble())
        return std::nullopt;
    StreetImagery::Picture picture;
    picture.id = obj.value(QStringLiteral("id")).toString();
    picture.sequenceId = sequenceId;
    picture.coordinate = QGeoCoordinate(coords.at(1).toDouble(), coords.at(0).toDouble());
    if (source == StreetImageryLayer::MapillaryProvider) {
        const auto timestamp = props.value(QStringLiteral("captured_at"));
        const double millis = timestamp.toDouble();
        if (!timestamp.isDouble() || !std::isfinite(millis)
            || millis < -0x1p63 || millis >= 0x1p63)
            return std::nullopt;
    }
    picture.capturedAt = source == StreetImageryLayer::PanoramaxProvider
        ? QDateTime::fromString(props.value(QStringLiteral("datetime")).toString(), Qt::ISODate)
        : QDateTime::fromMSecsSinceEpoch(qint64(props.value(QStringLiteral("captured_at")).toDouble()), Qt::UTC);
    picture.panorama = props.value(QStringLiteral("is_pano")).toBool()
        || props.value(QStringLiteral("view:projection")).toString() == QStringLiteral("equirectangular")
        || props.value(QStringLiteral("pers:interior_orientation")).toObject().value(QStringLiteral("field_of_view")).toDouble() == 360;
    const auto heading = props.value(source == StreetImageryLayer::PanoramaxProvider ? QStringLiteral("view:azimuth") : QStringLiteral("compass_angle"));
    if (heading.isDouble())
        picture.heading = heading.toDouble();
    for (const auto &provider : obj.value(QStringLiteral("providers")).toArray()) {
        const auto p = provider.toObject();
        if (p.value(QStringLiteral("roles")).toArray().contains(QStringLiteral("producer")))
            picture.accountId = p.value(QStringLiteral("id")).toString();
    }
    if (picture.id.isEmpty() || picture.id.size() > 128 || !picture.coordinate.isValid() || !picture.capturedAt.isValid())
        return std::nullopt;
    return picture;
}

struct SequenceContinuation {
    QUrl next;
    bool invalid;
};

SequenceContinuation sequenceContinuation(const QJsonObject &root, const QUrl &url,
                                          StreetImageryLayer::Provider provider)
{
    QUrl next;
    bool invalidPagination = false;
    if (provider == StreetImageryLayer::MapillaryProvider) {
        const auto paging = root.value(QStringLiteral("paging"));
        const auto nextValue = paging.toObject().value(QStringLiteral("next"));
        invalidPagination = (!paging.isUndefined() && !paging.isNull() && !paging.isObject())
            || (!nextValue.isUndefined() && !nextValue.isNull() && !nextValue.isString());
        const auto href = nextValue.toString();
        if (!href.isEmpty()) {
            const QUrl link(href, QUrl::StrictMode);
            if (!link.isValid())
                invalidPagination = true;
            else
                next = url.resolved(link);
        }
    } else {
        const auto links = root.value(QStringLiteral("links"));
        invalidPagination = !links.isUndefined() && !links.isNull() && !links.isArray();
        bool foundNext = false;
        for (const auto &link : links.toArray()) {
            if (!link.isObject()) {
                invalidPagination = true;
                continue;
            }
            const auto obj = link.toObject();
            if (!foundNext && obj.value(QStringLiteral("rel")).toString() == QStringLiteral("next")) {
                foundNext = true;
                const auto hrefValue = obj.value(QStringLiteral("href"));
                const auto href = hrefValue.toString();
                if (!hrefValue.isString() || href.isEmpty())
                    invalidPagination = true;
                else {
                    const QUrl nextLink(href, QUrl::StrictMode);
                    if (!nextLink.isValid())
                        invalidPagination = true;
                    else
                        next = url.resolved(nextLink);
                }
            }
        }
    }
    if (next.hasFragment())
        next.setFragment(QString());
    return {next, invalidPagination};
}

constexpr int MaxViewportTiles = 32;
constexpr int CacheCost = 8 * 1024 * 1024;
constexpr qsizetype MaxContributorResponse = 1024 * 1024;
constexpr qsizetype MaxVisiblePictures = 4096;
constexpr qsizetype MaxVisibleSequencePoints = 100000;
constexpr double MaxLatitude = 85.0511287798066;
constexpr double Pi = 3.14159265358979323846;

int tileRow(double latitude, int count)
{
    const double radians = std::clamp(latitude, -MaxLatitude, MaxLatitude) * Pi / 180;
    return std::clamp(int(count * (1 - std::asinh(std::tan(radians)) / Pi) / 2), 0, count - 1);
}

int tileColumn(double longitude, int count)
{
    return int(count * (longitude + 180) / 360);
}

qsizetype featureCost(const StreetImagery::Tile &tile)
{
    qsizetype cost = sizeof(StreetImagery::Tile);
    for (const auto &picture : tile.pictures) {
        cost += sizeof(picture) + sizeof(QChar)
            * (picture.id.size() + picture.sequenceId.size() + picture.accountId.size());
    }
    for (const auto &sequence : tile.sequences) {
        cost += sizeof(sequence) + sizeof(QChar) * sequence.accountId.size()
            + sizeof(QGeoCoordinate) * sequence.path.size();
    }
    return cost;
}

}

StreetImageryLayer::StreetImageryLayer(QSettings &settings, ApplicationProfiles *profiles,
                                       const QUrl &tileEndpoint, QObject *parent)
    : StreetImageryLayer(PanoramaxProvider, settings, profiles, {}, tileEndpoint, parent)
{
}

StreetImageryLayer::StreetImageryLayer(Provider provider, QSettings &settings,
                                       ApplicationProfiles *profiles, const QString &accessToken,
                                       const QUrl &tileEndpoint, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_profiles(profiles)
    , m_provider(provider)
    , m_accessToken(accessToken)
    , m_tileEndpoint(!tileEndpoint.isEmpty() ? tileEndpoint
          : provider == PanoramaxProvider ? QUrl(QStringLiteral("https://api.panoramax.xyz/api/map/2/"))
          : !accessToken.isEmpty() ? QUrl(QStringLiteral("https://tiles.mapillary.com/maps/vtp/mly1_public/2/"))
          : QUrl())
    , m_photoEndpoint(provider == MapillaryProvider
          ? QUrl(QStringLiteral("https://osmand.net/api/mapillary/get_photo")) : QUrl())
    , m_sequenceEndpoint(provider == PanoramaxProvider
          ? QUrl(QStringLiteral("https://api.panoramax.xyz/api/"))
          : !accessToken.isEmpty() ? QUrl(QStringLiteral("https://graph.mapillary.com/")) : QUrl())
    , m_cache(CacheCost)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(200);
    connect(&m_settle, &QTimer::timeout, this, &StreetImageryLayer::loadViewport);
    if (m_profiles)
        connect(m_profiles, &ApplicationProfiles::activeChanged, this, &StreetImageryLayer::restorePreference);
    const QString prefix = m_provider == MapillaryProvider ? QStringLiteral("mapillary/")
                                                           : QStringLiteral("panoramax/");
    m_filters.from = m_settings.value(prefix + QStringLiteral("from")).toDate();
    m_filters.through = m_settings.value(prefix + QStringLiteral("through")).toDate();
    m_filters.panoramaOnly = m_settings.value(prefix + QStringLiteral("panoramaOnly"), false).toBool();
    m_contributor = m_settings.value(prefix + QStringLiteral("contributor")).toString();
    m_contributorLabel = m_settings.value(prefix + QStringLiteral("contributorLabel")).toString();
    restorePreference();
}

QString StreetImageryLayer::TileKey::path() const
{
    return QStringLiteral("%1/%2/%3.mvt").arg(zoom).arg(x).arg(y);
}

bool StreetImageryLayer::TileKey::operator==(const TileKey &other) const
{
    return zoom == other.zoom && x == other.x && y == other.y;
}

int StreetImageryLayer::minimumZoom() const
{
    return m_provider == PanoramaxProvider ? Panoramax::SequenceZoom : Mapillary::SequenceZoom;
}

int StreetImageryLayer::cacheLimit() const
{
    return CacheCost;
}

QList<StreetImageryLayer::TileKey> StreetImageryLayer::visibleTiles(const QGeoRectangle &bounds, int zoom) const
{
    if (!bounds.isValid() || bounds.isEmpty() || zoom < minimumZoom() || zoom > 22)
        return {};
    const int sourceZoom = m_provider == PanoramaxProvider
        ? (zoom < Panoramax::PictureZoom ? Panoramax::SequenceZoom : Panoramax::PictureZoom)
        : (zoom < Mapillary::ImageDisplayZoom ? Mapillary::SequenceZoom : Mapillary::ImageZoom);
    const int count = 1 << sourceZoom;
    const auto topLeft = bounds.topLeft();
    const auto bottomRight = bounds.bottomRight();
    const int firstColumn = std::min(tileColumn(topLeft.longitude(), count), count - 1);
    int lastColumn = std::min(tileColumn(bottomRight.longitude(), count), count - 1);
    if (topLeft.longitude() > bottomRight.longitude())
        lastColumn += count;
    const int firstRow = tileRow(topLeft.latitude(), count);
    const int lastRow = tileRow(bottomRight.latitude(), count);
    if (qint64(lastColumn - firstColumn + 1) * (lastRow - firstRow + 1) > MaxViewportTiles)
        return {};

    QList<TileKey> result;
    for (int x = firstColumn; x <= lastColumn; ++x) {
        for (int y = firstRow; y <= lastRow; ++y)
            result.append({sourceZoom, x % count, y});
    }
    return result;
}

QUrl StreetImageryLayer::tileUrl(const TileKey &tile) const
{
    if (m_provider == PanoramaxProvider)
        return m_tileEndpoint.resolved(QUrl(tile.path()));
    QUrl url = m_tileEndpoint.resolved(QUrl(QStringLiteral("%1/%2/%3/").arg(tile.zoom).arg(tile.x).arg(tile.y)));
    if (!m_accessToken.isEmpty()) {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("access_token"), QString::fromLatin1(QUrl::toPercentEncoding(m_accessToken)));
        url.setQuery(query);
    }
    return url;
}

bool StreetImageryLayer::setFilters(const QDate &from, const QDate &through, bool panoramaOnly)
{
    if (from.isValid() && through.isValid() && from > through)
        return false;
    if (m_filters.from == from && m_filters.through == through && m_filters.panoramaOnly == panoramaOnly)
        return true;
    m_filters = {from, through, panoramaOnly};
    const QString prefix = m_provider == MapillaryProvider ? QStringLiteral("mapillary/")
                                                           : QStringLiteral("panoramax/");
    m_settings.setValue(prefix + QStringLiteral("from"), from);
    m_settings.setValue(prefix + QStringLiteral("through"), through);
    m_settings.setValue(prefix + QStringLiteral("panoramaOnly"), panoramaOnly);
    collectFeatures();
    emit filtersChanged();
    return true;
}

bool StreetImageryLayer::setContributor(const QString &contributor)
{
    return setContributorWithLabel(contributor, {});
}

bool StreetImageryLayer::setContributorWithLabel(const QString &contributor, const QString &label)
{
    if (m_provider != PanoramaxProvider || contributor.size() > 128 || label.size() > 256)
        return false;
    const QString value = contributor.trimmed();
    const QString display = value.isEmpty() ? QString() : label.trimmed();
    if (value == m_contributor && display == m_contributorLabel)
        return true;
    m_contributor = value;
    m_contributorLabel = display;
    m_settings.setValue(QStringLiteral("panoramax/contributor"), value);
    m_settings.setValue(QStringLiteral("panoramax/contributorLabel"), display);
    collectFeatures();
    emit filtersChanged();
    return true;
}

void StreetImageryLayer::cancelContributorLookup()
{
    if (m_contributorReply) {
        disconnect(m_contributorReply, nullptr, this, nullptr);
        m_contributorReply->abort();
        m_contributorReply->deleteLater();
        m_contributorReply.clear();
    }
    m_contributorLookupError.clear();
    m_contributorLookupId.clear();
    m_contributorLookupLabel.clear();
    emit contributorLookupChanged();
}

void StreetImageryLayer::lookupContributor(const QString &name)
{
    cancelContributorLookup();
    const QString queryText = name.trimmed();
    if (m_provider != PanoramaxProvider || queryText.isEmpty())
        return;
    if (queryText.size() > 128) {
        m_contributorLookupError = tr("Contributor search must be 128 characters or fewer. Your current filters are unchanged.");
        emit contributorLookupChanged();
        return;
    }
    QUrl url = m_contributorEndpoint;
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(queryText)));
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply = m_network.get(request);
    m_contributorReply = reply;
    emit contributorLookupChanged();
    auto body = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, body] {
        body->append(reply->read(MaxContributorResponse + 1 - body->size()));
        if (body->size() > MaxContributorResponse)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, queryText] {
        if (m_contributorReply != reply)
            return;
        m_contributorReply.clear();
        if (reply->isOpen() && body->size() <= MaxContributorResponse)
            body->append(reply->read(MaxContributorResponse + 1 - body->size()));
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(*body, &error);
        if (reply->error() != QNetworkReply::NoError
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
            || body->size() > MaxContributorResponse
            || error.error != QJsonParseError::NoError || !document.isObject()
            || !document.object().value(QStringLiteral("features")).isArray()) {
            m_contributorLookupError = tr("Could not look up contributors. Your current filters are unchanged.");
        } else {
            const auto features = document.object().value(QStringLiteral("features")).toArray();
            QJsonObject best;
            for (const auto &entry : features) {
                if (!entry.isObject())
                    continue;
                const auto user = entry.toObject();
                const auto id = user.value(QStringLiteral("id")).toString();
                auto label = user.value(QStringLiteral("label")).toString();
                if (label.trimmed().isEmpty())
                    label = user.value(QStringLiteral("name")).toString();
                if (id.trimmed().isEmpty() || id.size() > 128 || label.trimmed().isEmpty() || label.size() > 256)
                    continue;
                if (best.isEmpty())
                    best = user;
                if (queryText.compare(user.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive) == 0
                    || queryText.compare(user.value(QStringLiteral("label")).toString(), Qt::CaseInsensitive) == 0) {
                    best = user;
                    break;
                }
            }
            const auto id = best.value(QStringLiteral("id")).toString();
            auto label = best.value(QStringLiteral("label")).toString();
            if (label.trimmed().isEmpty())
                label = best.value(QStringLiteral("name")).toString();
            if (id.isEmpty() || id.size() > 128 || label.isEmpty() || label.size() > 256)
                m_contributorLookupError = tr("No matching contributor found. Your current filters are unchanged.");
            else {
                m_contributorLookupId = id;
                m_contributorLookupLabel = label;
            }
        }
        reply->deleteLater();
        emit contributorLookupChanged();
    });
}

void StreetImageryLayer::clearCache()
{
    stopRequest();
    ++m_sequenceGeneration;
    if (m_sequenceReply) {
        disconnect(m_sequenceReply, nullptr, this, nullptr);
        m_sequenceReply->abort();
        m_sequenceReply->deleteLater();
        m_sequenceReply.clear();
    }
    m_sequencePictures.clear();
    m_sequencePictureIds.clear();
    m_sequencePhotos.clear();
    m_sequencePages.clear();
    m_sequenceId.clear();
    m_sequenceLoading = false;
    m_sequenceError.clear();
    emit sequenceChanged();
    m_cache.clear();
    emit cacheChanged();
    m_tiles.clear();
    m_pending.clear();
    collectFeatures();
    schedule();
}

void StreetImageryLayer::retry()
{
    stopRequest();
    m_tiles.clear();
    m_pending.clear();
    setStatus(false);
    schedule();
}

void StreetImageryLayer::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    emit enabledChanged();
    schedule();
}

void StreetImageryLayer::setShowOnMap(bool show)
{
    if (m_showOnMap == show)
        return;
    m_settings.setValue(preferenceKey(), show);
    m_showOnMap = show;
    emit showOnMapChanged();
    schedule();
}

QString StreetImageryLayer::preferenceKey() const
{
    const QString key = m_provider == PanoramaxProvider ? QStringLiteral("panoramax/showOnMap")
                                                       : QStringLiteral("mapillary/showOnMap");
    return m_profiles ? QStringLiteral("profiles/%1/%2").arg(m_profiles->active(), key) : key;
}

void StreetImageryLayer::restorePreference()
{
    const bool show = m_settings.value(preferenceKey(), false).toBool();
    if (m_showOnMap == show)
        return;
    m_showOnMap = show;
    emit showOnMapChanged();
    schedule();
}

void StreetImageryLayer::setViewport(const QGeoRectangle &bounds, int zoom)
{
    if (m_bounds == bounds && m_zoom == zoom)
        return;
    m_bounds = bounds;
    m_zoom = zoom;
    schedule();
}

QUrl StreetImageryLayer::viewerUrl(const QString &pictureId)
{
    if (pictureId.isEmpty() || pictureId.size() > 128)
        return {};
    QUrl url(QStringLiteral("https://api.panoramax.xyz/"));
    url.setFragment(QStringLiteral("focus=pic&pic=") + QString::fromLatin1(QUrl::toPercentEncoding(pictureId)),
                    QUrl::StrictMode);
    return url;
}

QUrl StreetImageryLayer::photoUrl(const QString &pictureId) const
{
    if (m_provider == PanoramaxProvider)
        return m_sequencePhotos.value(pictureId);
    if (m_photoEndpoint.isEmpty() || pictureId.isEmpty() || pictureId.size() > 128)
        return {};
    QUrl url = m_photoEndpoint;
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("hires"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("photo_id"), QString::fromLatin1(QUrl::toPercentEncoding(pictureId)));
    url.setQuery(query);
    return url;
}

QVariantMap StreetImageryLayer::pictureDetails(const QString &pictureId) const
{
    const auto pictures = m_features.pictures + m_sequencePictures;
    for (const auto &picture : pictures) {
        if (picture.id != pictureId)
            continue;
        QUrl url = viewerUrl(picture.id);
        if (m_provider == MapillaryProvider) {
            url = QUrl(QStringLiteral("https://osmand.net/api/mapillary/photo-viewer"));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("photo_id"), QString::fromLatin1(QUrl::toPercentEncoding(picture.id)));
            url.setQuery(query);
        }
        return {
            {QStringLiteral("id"), picture.id},
            {QStringLiteral("capturedAt"), picture.capturedAt},
            {QStringLiteral("hasCaptureDate"), picture.capturedAt.isValid()},
            {QStringLiteral("heading"), picture.heading ? QVariant(*picture.heading) : QVariant()},
            {QStringLiteral("panorama"), picture.panorama},
            {QStringLiteral("sequenceId"), picture.sequenceId},
            {QStringLiteral("coordinate"), QVariant::fromValue(picture.coordinate)},
            {QStringLiteral("url"), url}
        };
    }
    return {};
}

QVariantMap StreetImageryLayer::sequenceNeighbor(const QString &pictureId, int direction) const
{
    if (direction != -1 && direction != 1)
        return {};
    const auto pictures = m_features.pictures + m_sequencePictures;
    const auto current = std::find_if(pictures.cbegin(), pictures.cend(),
                                       [&pictureId](const auto &picture) { return picture.id == pictureId; });
    if (current == pictures.cend() || current->sequenceId.isEmpty() || !current->capturedAt.isValid())
        return {};
    QList<StreetImagery::Picture> sequence;
    QSet<QString> seen;
    for (const auto &picture : pictures) {
        if (picture.sequenceId == current->sequenceId && picture.capturedAt.isValid()
            && !seen.contains(picture.id) && acceptsPicture(picture)
            && (m_provider != PanoramaxProvider || m_contributor.isEmpty() || picture.accountId == m_contributor)) {
            sequence.append(picture);
            seen.insert(picture.id);
        }
    }
    std::sort(sequence.begin(), sequence.end(), [](const auto &a, const auto &b) {
        return a.capturedAt == b.capturedAt ? a.id < b.id : a.capturedAt < b.capturedAt;
    });
    for (qsizetype i = 0; i < sequence.size(); ++i) {
        if (sequence.at(i).id == pictureId) {
            const qsizetype next = i + direction;
            return next >= 0 && next < sequence.size() ? pictureDetails(sequence.at(next).id) : QVariantMap{};
        }
    }
    return {};
}

QString StreetImageryLayer::sequenceStatus(const QString &pictureId) const
{
    const auto details = pictureDetails(pictureId);
    const bool currentSequence = !m_sequenceId.isEmpty()
        && details.value(QStringLiteral("sequenceId")).toString() == m_sequenceId;
    if (currentSequence && m_sequenceLoading)
        return tr("Loading sequence pictures…");
    if (currentSequence && !m_sequenceError.isEmpty())
        return m_sequenceError;
    if (currentSequence) {
        if (!sequenceNeighbor(pictureId, -1).isEmpty() || !sequenceNeighbor(pictureId, 1).isEmpty())
            return tr("Sequence pictures loaded.");
        return tr("No other pictures in this sequence match the filters.");
    }
    const auto current = std::find_if(m_features.pictures.cbegin(), m_features.pictures.cend(),
                                      [&pictureId](const auto &picture) { return picture.id == pictureId; });
    if (current == m_features.pictures.cend())
        return m_loading ? tr("Loading nearby sequence pictures…")
                         : tr("This picture is no longer in the loaded imagery. Move the map back or retry.");
    if (current->sequenceId.isEmpty() || !current->capturedAt.isValid())
        return tr("Sequence navigation is unavailable for this picture.");
    if (!sequenceNeighbor(pictureId, -1).isEmpty() || !sequenceNeighbor(pictureId, 1).isEmpty())
        return tr("Sequence navigation is limited to loaded pictures.");
    return m_loading ? tr("Loading nearby sequence pictures…")
                     : tr("No other pictures in this sequence are currently loaded.");
}

void StreetImageryLayer::retrySequence(const QString &pictureId)
{
    startSequence(pictureId, true);
}

void StreetImageryLayer::loadSequence(const QString &pictureId)
{
    startSequence(pictureId, false);
}

void StreetImageryLayer::startSequence(const QString &pictureId, bool force)
{
    const auto details = pictureDetails(pictureId);
    const QString sequence = details.value(QStringLiteral("sequenceId")).toString();
    if (!force && sequence == m_sequenceId && (m_sequenceLoading || m_sequenceError.isEmpty()))
        return;
    const quint64 generation = ++m_sequenceGeneration;
    if (m_sequenceReply) {
        disconnect(m_sequenceReply, nullptr, this, nullptr);
        m_sequenceReply->abort();
        m_sequenceReply->deleteLater();
        m_sequenceReply.clear();
    }
    m_sequenceId = sequence;
    m_sequencePictures.clear();
    m_sequencePictureIds.clear();
    m_sequencePhotos.clear();
    m_sequencePages.clear();
    m_sequenceError.clear();
    if (sequence.isEmpty() || m_sequenceEndpoint.isEmpty()) {
        m_sequenceLoading = false;
        emit sequenceChanged();
        return;
    }
    m_sequenceLoading = true;
    emit sequenceChanged();
    if (generation != m_sequenceGeneration || !m_sequenceLoading)
        return;
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(sequence));
    QUrl url = m_provider == PanoramaxProvider
        ? m_sequenceEndpoint.resolved(QUrl(QStringLiteral("collections/%1/items").arg(encoded)))
        : m_sequenceEndpoint.resolved(QUrl(QStringLiteral("images")));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), m_provider == PanoramaxProvider ? QStringLiteral("100") : QStringLiteral("2000"));
    if (m_provider == MapillaryProvider) {
        query.addQueryItem(QStringLiteral("sequence_ids"), QString::fromLatin1(QUrl::toPercentEncoding(sequence)));
        query.addQueryItem(QStringLiteral("fields"), QStringLiteral("id,geometry,captured_at,compass_angle,is_pano,sequence"));
    }
    url.setQuery(query);
    requestSequencePage(url, 0, generation);
}

void StreetImageryLayer::requestSequencePage(const QUrl &url, int page, quint64 generation)
{
    if (generation != m_sequenceGeneration || !m_sequenceLoading)
        return;
    m_sequencePages.insert(url);
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "osmlin");
    if (m_provider == MapillaryProvider && !m_accessToken.isEmpty())
        request.setRawHeader("Authorization", QByteArray("OAuth ") + m_accessToken.toUtf8());
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply = m_network.get(request);
    m_sequenceReply = reply;
    auto body = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, body] {
        body->append(reply->read(2 * 1024 * 1024 + 1 - body->size()));
        if (body->size() > 2 * 1024 * 1024)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, url, page, generation] {
        if (generation != m_sequenceGeneration)
            return;
        body->append(reply->read(2 * 1024 * 1024 + 1 - body->size()));
        const auto document = QJsonDocument::fromJson(*body);
        const bool ok = reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && body->size() <= 2 * 1024 * 1024 && document.isObject()
            && document.object().value(m_provider == PanoramaxProvider ? QStringLiteral("features") : QStringLiteral("data")).isArray();
        m_sequenceReply.clear();
        reply->deleteLater();
        if (!ok) {
            m_sequenceLoading = false;
            m_sequenceError = tr("Could not load the sequence. Retry.");
            emit sequenceChanged();
            return;
        }
        const auto root = document.object();
        const auto entries = root.value(m_provider == PanoramaxProvider ? QStringLiteral("features") : QStringLiteral("data")).toArray();
        bool truncated = false;
        for (const auto &entry : entries) {
            const auto obj = entry.toObject();
            const auto decoded = sequencePicture(obj, m_provider, m_sequenceId);
            if (!decoded)
                continue;
            const auto &picture = *decoded;
            if (m_sequencePictureIds.contains(picture.id))
                continue;
            if (m_sequencePictures.size() >= 10000) {
                truncated = true;
                break;
            }
            const QUrl photo(obj.value(QStringLiteral("assets")).toObject().value(QStringLiteral("sd")).toObject().value(QStringLiteral("href")).toString());
            if (photo.scheme() == QStringLiteral("https")
                || (url.host() == QStringLiteral("127.0.0.1") && photo.scheme() == QStringLiteral("http") && photo.host() == url.host()))
                m_sequencePhotos.insert(picture.id, photo);
            m_sequencePictures.append(picture);
            m_sequencePictureIds.insert(picture.id);
        }
        const auto [next, invalidPagination] = sequenceContinuation(root, url, m_provider);
        if (!invalidPagination && !next.isEmpty() && next.scheme() == m_sequenceEndpoint.scheme()
            && next.host() == m_sequenceEndpoint.host() && next.port() == m_sequenceEndpoint.port()
            && next.userInfo().isEmpty() && !m_sequencePages.contains(next) && page < 99
            && !truncated && m_sequencePictures.size() < 10000) {
            emit sequenceChanged();
            if (generation == m_sequenceGeneration && m_sequenceLoading)
                requestSequencePage(next, page + 1, generation);
            return;
        }
        m_sequenceLoading = false;
        if (truncated || invalidPagination || !next.isEmpty()
            || (m_provider == MapillaryProvider && entries.size() >= 2000))
            m_sequenceError = tr("The sequence could not be loaded completely.");
        emit sequenceChanged();
    });
}

void StreetImageryLayer::schedule()
{
    if (!available() || !m_enabled || !m_showOnMap || m_zoom < minimumZoom() || m_zoom > 22
        || m_bounds.isEmpty()) {
        m_settle.stop();
        stopRequest();
        m_tiles.clear();
        m_pending.clear();
        collectFeatures();
        setStatus(false);
    } else {
        m_settle.start();
    }
}

void StreetImageryLayer::loadViewport()
{
    auto tiles = visibleTiles(m_bounds, m_zoom);
    if (tiles.isEmpty() && m_bounds.isValid() && !m_bounds.isEmpty()) {
        stopRequest();
        m_tiles.clear();
        m_pending.clear();
        collectFeatures();
        setStatus(false, tr("The visible area is too large to load street imagery. Zoom in."));
        return;
    }
    if (tiles == m_tiles)
        return;
    stopRequest();
    m_tiles = std::move(tiles);
    m_pending.clear();
    for (const auto &tile : std::as_const(m_tiles)) {
        if (!m_cache.contains(tile.path()))
            m_pending.append(tile);
    }
    collectFeatures();
    setStatus(!m_pending.isEmpty());
    requestNext();
}

void StreetImageryLayer::requestNext()
{
    if (m_pending.isEmpty() || !m_enabled || !m_showOnMap) {
        setStatus(false, m_error);
        return;
    }
    const TileKey tile = m_pending.takeFirst();
    QNetworkRequest request(tileUrl(tile));
    request.setRawHeader("User-Agent", "osmlin");
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);

    m_response.clear();
    m_reply = m_network.get(request);
    m_reply->setReadBufferSize(64 * 1024);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        m_response.append(m_reply->read(Panoramax::MaxTileBytes + 1 - m_response.size()));
        if (m_response.size() > Panoramax::MaxTileBytes)
            m_reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, tile] {
        auto *reply = m_reply.data();
        m_reply.clear();
        m_response.append(reply->read(Panoramax::MaxTileBytes + 1 - m_response.size()));
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();

        std::optional<StreetImagery::Tile> decoded;
        if (ok && status == 200)
            decoded = m_provider == PanoramaxProvider
                ? Panoramax::decodeTile(m_response, tile.zoom, tile.x, tile.y)
                : Mapillary::decodeTile(m_response, tile.zoom, tile.x, tile.y);
        else if (status == 204 || status == 404)
            decoded = StreetImagery::Tile{};
        if (decoded) {
            const qsizetype cost = featureCost(*decoded);
            if (cost > m_cache.maxCost()) {
                setStatus(true, tr("A street imagery tile exceeds the cache limit."));
            } else {
                m_cache.insert(tile.path(), new StreetImagery::Tile(std::move(*decoded)), int(cost));
                emit cacheChanged();
                collectFeatures();
            }
        } else {
            setStatus(true, m_provider == PanoramaxProvider ? tr("Could not load Panoramax imagery.")
                                                           : tr("Could not load Mapillary imagery."));
        }
        requestNext();
    });
}

bool StreetImageryLayer::acceptsPicture(const StreetImagery::Picture &picture) const
{
    if (m_provider != PanoramaxProvider)
        return m_filters.accepts(picture);
    const auto date = picture.capturedOn.isValid() ? picture.capturedOn : picture.capturedAt.toLocalTime().date();
    return (!m_filters.panoramaOnly || picture.panorama)
        && (!m_filters.from.isValid() || (date.isValid() && date >= m_filters.from))
        && (!m_filters.through.isValid() || (date.isValid() && date <= m_filters.through));
}

void StreetImageryLayer::collectFeatures()
{
    const bool hadFeatures = !m_features.pictures.isEmpty() || !m_features.sequences.isEmpty();
    StreetImagery::Tile visible;
    QSet<QString> pictureIds;
    qsizetype sequencePoints = 0;
    for (const auto &key : std::as_const(m_tiles)) {
        const auto *tile = m_cache.object(key.path());
        if (!tile)
            continue;
        for (const auto &sequence : tile->sequences) {
            const auto sequenceDate = sequence.capturedOn.isValid()
                ? sequence.capturedOn : sequence.capturedAt.toLocalTime().date();
            if (m_provider == PanoramaxProvider
                && ((!m_contributor.isEmpty() && sequence.accountId != m_contributor)
                    || (m_filters.from.isValid() && (!sequenceDate.isValid() || sequenceDate < m_filters.from))
                    || (m_filters.through.isValid() && (!sequenceDate.isValid() || sequenceDate > m_filters.through))
                    || (m_filters.panoramaOnly && !sequence.panorama.value_or(false))))
                continue;
            if (m_provider == MapillaryProvider
                && ((m_filters.from.isValid() && (!sequenceDate.isValid() || sequenceDate < m_filters.from))
                    || (m_filters.through.isValid() && (!sequenceDate.isValid() || sequenceDate > m_filters.through))
                    || (m_filters.panoramaOnly && !sequence.panorama.value_or(false))))
                continue;
            if (sequence.path.size() > MaxVisibleSequencePoints - sequencePoints)
                break;
            visible.sequences.append(sequence);
            sequencePoints += sequence.path.size();
        }
        for (const auto &picture : tile->pictures) {
            if (visible.pictures.size() >= MaxVisiblePictures)
                break;
            if (pictureIds.contains(picture.id) || !acceptsPicture(picture)
                || (m_provider == PanoramaxProvider && !m_contributor.isEmpty()
                    && picture.accountId != m_contributor))
                continue;
            pictureIds.insert(picture.id);
            visible.pictures.append(picture);
        }
    }
    m_features = std::move(visible);
    if (hadFeatures || !m_features.pictures.isEmpty() || !m_features.sequences.isEmpty())
        emit featuresChanged();
}

void StreetImageryLayer::stopRequest()
{
    if (auto *reply = m_reply.data()) {
        m_reply.clear();
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_response.clear();
}

void StreetImageryLayer::setStatus(bool loading, const QString &error)
{
    if (m_loading == loading && m_error == error)
        return;
    m_loading = loading;
    m_error = error;
    emit statusChanged();
}
