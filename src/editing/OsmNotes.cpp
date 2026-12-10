#include "OsmNotes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QStringList>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include <algorithm>
#include <limits>
#include <utility>

namespace {
constexpr qsizetype maxBytes = 4 * 1024 * 1024;
constexpr qsizetype maxDrafts = 1000;

QString bboxQuery(const QGeoRectangle &bounds)
{
    return QStringLiteral("%1,%2,%3,%4")
        .arg(bounds.topLeft().longitude(), 0, 'f', 7)
        .arg(bounds.bottomRight().latitude(), 0, 'f', 7)
        .arg(bounds.bottomRight().longitude(), 0, 'f', 7)
        .arg(bounds.topLeft().latitude(), 0, 'f', 7);
}
}

bool OsmNotes::Pin::operator==(const Pin &other) const
{
    return id == other.id && location == other.location && closed == other.closed && draft == other.draft;
}

OsmNotes::OsmNotes(QString path, QSettings &settings, QUrl endpoint, OsmAccount *account)
    : m_path(std::move(path)), m_draftLock(m_path + QStringLiteral(".lock")), m_settings(settings),
      m_endpoint(std::move(endpoint)), m_account(account)
{
    m_draftLock.setStaleLockTime(0);
    loadDrafts();
}

bool OsmNotes::loadDrafts()
{
    QList<Note> drafts;
    m_draftsReadable = true;
    QFile file(m_path);
    if (file.exists()) {
        const auto json = file.open(QIODevice::ReadOnly) && file.size() <= maxBytes
            ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
        const auto value = json.object().value(QStringLiteral("items"));
        const auto items = value.toArray();
        m_draftsReadable = value.isArray() && items.size() <= maxDrafts;
        if (m_draftsReadable) {
            for (const auto &item : items) {
                const auto object = item.toObject();
                Note note;
                note.id = object.value(QStringLiteral("id")).toString();
                note.location = {object.value(QStringLiteral("lon")).toDouble(qQNaN()),
                                 object.value(QStringLiteral("lat")).toDouble(qQNaN())};
                note.action = object.value(QStringLiteral("action")).toString();
                note.text = object.value(QStringLiteral("text")).toString();
                note.publicationUncertain = object.value(QStringLiteral("publicationUncertain")).toBool();
                if (!validDraft(note) || std::any_of(drafts.cbegin(), drafts.cend(), [&note](const Note &row) {
                        return row.id == note.id;
                    })) {
                    m_draftsReadable = false;
                    drafts.clear();
                    break;
                }
                drafts.append(std::move(note));
            }
        }
    }
    if (drafts != m_drafts) {
        m_drafts = std::move(drafts);
        // A refresh may happen under the draft lock; notify after the caller
        // gets a chance to finish its checks and update the drafts.
        QMetaObject::invokeMethod(this, &OsmNotes::notesChanged, Qt::QueuedConnection);
    }
    if (!m_draftsReadable)
        setError(tr("Could not read the saved OpenStreetMap note drafts."));
    return m_draftsReadable;
}

bool OsmNotes::lockDrafts()
{
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()) || !m_draftLock.tryLock(0)) {
        setError(tr("Another OpenStreetMap note operation is in progress."));
        return false;
    }
    if (!loadDrafts()) {
        m_draftLock.unlock();
        return false;
    }
    return true;
}

OsmNotes::~OsmNotes()
{
    for (auto *reply : {m_reply, m_publishReply}) {
        if (reply) {
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
        }
    }
}

bool OsmNotes::nearbyEnabled() const { return m_nearbyEnabled; }
bool OsmNotes::showClosed() const { return m_showClosed; }
bool OsmNotes::loading() const { return m_loading; }
QString OsmNotes::error() const { return m_error; }
QString OsmNotes::publishingDraftId() const { return m_publishingDraftId; }
QString OsmNotes::publicationError() const { return m_publicationError; }

QString OsmNotes::preferenceKey(const QString &name) const
{
    return QStringLiteral("profiles/%1/osmNotes/%2").arg(m_profile, name);
}

void OsmNotes::setProfile(const QString &profile)
{
    if (profile == m_profile)
        return;
    m_profile = profile;
    m_nearbyEnabled = m_settings.value(preferenceKey(QStringLiteral("nearby")), false).toBool();
    m_showClosed = m_settings.value(preferenceKey(QStringLiteral("closed")), false).toBool();
    emit preferencesChanged();
    emit notesChanged();
    if (m_nearbyEnabled)
        requestNearby();
    else
        clearNearby();
}

void OsmNotes::setNearbyEnabled(bool enabled)
{
    if (enabled == m_nearbyEnabled)
        return;
    m_nearbyEnabled = enabled;
    m_settings.setValue(preferenceKey(QStringLiteral("nearby")), enabled);
    emit preferencesChanged();
    if (enabled)
        requestNearby();
    else
        clearNearby();
}

void OsmNotes::setShowClosed(bool enabled)
{
    if (enabled == m_showClosed)
        return;
    m_showClosed = enabled;
    m_settings.setValue(preferenceKey(QStringLiteral("closed")), enabled);
    emit preferencesChanged();
    emit notesChanged();
}

QVariantMap OsmNotes::describe(const Note &note)
{
    const auto first = note.comments.value(0).toMap();
    return {{QStringLiteral("id"), note.id}, {QStringLiteral("location"), note.location},
            {QStringLiteral("closed"), note.closed}, {QStringLiteral("action"), note.action},
            {QStringLiteral("text"), note.text}, {QStringLiteral("comments"), note.comments},
            {QStringLiteral("publicationUncertain"), note.publicationUncertain},
            {QStringLiteral("title"), note.action.isEmpty() ? first.value(QStringLiteral("text")) : note.text}};
}

QVariantList OsmNotes::drafts() const
{
    QVariantList result;
    for (const auto &note : m_drafts)
        result.append(describe(note));
    return result;
}

QVariantMap OsmNotes::draft(const QString &id) const
{
    const auto match = std::find_if(m_drafts.cbegin(), m_drafts.cend(), [&id](const Note &note) {
        return note.id == id;
    });
    return match == m_drafts.cend() ? QVariantMap{} : describe(*match);
}

QVariantMap OsmNotes::details(const QString &id) const
{
    const auto matches = [&id](const Note &note) { return note.id == id; };
    const auto nearby = std::find_if(m_nearby.cbegin(), m_nearby.cend(), matches);
    const Note *remote = nearby != m_nearby.cend() ? &*nearby
        : m_lastPublished && matches(*m_lastPublished) ? &*m_lastPublished : nullptr;
    auto result = draft(id);
    if (!result.isEmpty()) {
        if (remote) {
            result.insert(QStringLiteral("comments"), remote->comments);
            result.insert(QStringLiteral("closed"), remote->closed);
        }
        return result;
    }
    return remote ? describe(*remote) : QVariantMap();
}

QList<OsmNotes::Pin> OsmNotes::pins() const
{
    QList<Pin> result;
    for (const auto &note : m_drafts)
        result.append({note.id, note.location, false, true});
    for (const auto &note : m_nearby) {
        if ((!note.closed || m_showClosed) && !m_viewport.isEmpty()
            && std::none_of(m_drafts.cbegin(), m_drafts.cend(), [&note](const Note &draft) { return draft.id == note.id; }))
            result.append({note.id, note.location, note.closed, false});
    }
    return result;
}

bool OsmNotes::validDraft(const Note &note)
{
    bool number = false;
    const auto id = note.id.toLongLong(&number);
    const bool create = note.action == QStringLiteral("CREATE");
    const bool comment = note.action == QStringLiteral("MODIFY");
    const bool stateChange = note.action == QStringLiteral("DELETE") || note.action == QStringLiteral("REOPEN");
    return number && note.id == QString::number(id) && QGeoCoordinate(note.location.y(), note.location.x()).isValid()
        && note.text.size() <= 1000 && ((create && id <= -2) || ((comment || stateChange) && id > 0))
        && (!(create || comment) || !note.text.trimmed().isEmpty());
}

bool OsmNotes::saveDraft(const QString &id, const QPointF &location, const QString &action, const QString &text)
{
    if ((!id.isEmpty() && id == m_publishingDraftId) || m_confirmedDrafts.contains(id))
        return false;
    if (!lockDrafts())
        return false;
    const auto unlock = qScopeGuard([this] { m_draftLock.unlock(); });
    auto drafts = m_drafts;
    auto existing = std::find_if(drafts.begin(), drafts.end(), [&id](const Note &note) { return note.id == id; });
    if (existing != drafts.end() && existing->publicationUncertain) {
        setError(tr("Check OpenStreetMap before retrying or discarding this draft."));
        return false;
    }
    Note draft{id, location, false, {}, action, text.trimmed()};
    if (id.isEmpty() && action == QStringLiteral("CREATE")) {
        qint64 next = -1;
        for (const auto &note : std::as_const(drafts))
            next = std::min(next, note.id.toLongLong());
        if (next == std::numeric_limits<qint64>::min()) {
            setError(tr("Could not assign a new note draft ID."));
            return false;
        }
        draft.id = QString::number(next - 1);
    }
    if (!validDraft(draft)) {
        setError(tr("Enter valid text and a map location for the note draft."));
        return false;
    }
    if (existing == drafts.end())
        drafts.prepend(std::move(draft));
    else
        *existing = std::move(draft);
    return writeDrafts(std::move(drafts));
}

bool OsmNotes::removeDraft(const QString &id)
{
    if (id == m_publishingDraftId)
        return false;
    if (!lockDrafts())
        return false;
    const auto unlock = qScopeGuard([this] { m_draftLock.unlock(); });
    auto drafts = m_drafts;
    if (!drafts.removeIf([&id](const Note &note) { return note.id == id; }))
        return false;
    if (!writeDrafts(std::move(drafts)))
        return false;
    m_confirmedDrafts.remove(id);
    return true;
}

bool OsmNotes::writeDrafts(QList<Note> drafts)
{
    if (!m_draftsReadable || drafts.size() > maxDrafts) {
        setError(tr("Could not update the saved OpenStreetMap note drafts."));
        return false;
    }
    QJsonArray items;
    for (const auto &note : drafts) {
        QJsonObject item{{QStringLiteral("id"), note.id}, {QStringLiteral("lon"), note.location.x()},
                         {QStringLiteral("lat"), note.location.y()},
                         {QStringLiteral("action"), note.action}, {QStringLiteral("text"), note.text}};
        if (note.publicationUncertain)
            item.insert(QStringLiteral("publicationUncertain"), true);
        items.append(item);
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("items"), items}}).toJson(QJsonDocument::Compact);
    QSaveFile file(m_path);
    if (bytes.size() > maxBytes || !QDir().mkpath(QFileInfo(m_path).absolutePath())
        || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        setError(tr("Could not save the OpenStreetMap note draft."));
        return false;
    }
    m_drafts = std::move(drafts);
    setError({});
    emit notesChanged();
    return true;
}

void OsmNotes::setError(const QString &error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}

void OsmNotes::setPublicationError(const QString &error)
{
    if (error == m_publicationError)
        return;
    m_publicationError = error;
    emit publicationErrorChanged();
}

bool OsmNotes::publishNewDraft(const QString &id, bool retryUncertain)
{
    return publishDraft(id, retryUncertain, false);
}

bool OsmNotes::publishSignedInDraft(const QString &id, bool retryUncertain)
{
    return publishDraft(id, retryUncertain, true);
}

bool OsmNotes::publishIfUnchanged(const QString &id, const QVariantMap &expected, bool authenticated)
{
    return publishDraft(id, false, authenticated, &expected);
}

bool OsmNotes::publishDraft(const QString &id, bool retryUncertain, bool authenticated, const QVariantMap *expected)
{
    if (!m_publishingDraftId.isEmpty() || m_confirmedDrafts.contains(id))
        return false;
    if (!lockDrafts()) {
        setPublicationError(error());
        return false;
    }
    bool started = false;
    const auto unlock = qScopeGuard([this, &started] {
        if (!started)
            m_draftLock.unlock();
    });
    if (expected && draft(id) != *expected) {
        setPublicationError(tr("Draft changed after selection. Review it before publishing."));
        return false;
    }
    auto drafts = m_drafts;
    auto pending = std::find_if(drafts.begin(), drafts.end(), [&id](const Note &note) { return note.id == id; });
    if (pending == drafts.end() || (pending->publicationUncertain && !retryUncertain))
        return false;
    const Note attempt = *pending;
    const bool create = attempt.action == QStringLiteral("CREATE");
    if (!create && !authenticated)
        return false;

    auto url = m_endpoint;
    if (!create) {
        const auto operation = attempt.action == QStringLiteral("MODIFY") ? QStringLiteral("comment")
            : attempt.action == QStringLiteral("DELETE") ? QStringLiteral("close") : QStringLiteral("reopen");
        url.setPath(url.path() + u'/' + id + u'/' + operation);
    }
    // Keep an empty resolution/reopen message empty.
    const auto text = attempt.text.isEmpty() ? QString() : attempt.text + QStringLiteral("\n\n#osmlin");
    QString query;
    if (create)
        query = QStringLiteral("lat=%1&lon=%2&").arg(attempt.location.y(), 0, 'f', 7)
                                               .arg(attempt.location.x(), 0, 'f', 7);
    if (!text.isEmpty())
        query += QStringLiteral("text=") + QString::fromLatin1(QUrl::toPercentEncoding(text));
    url.setQuery(query.isEmpty() ? QString() : query, QUrl::StrictMode);
    QNetworkRequest request(url);
    if (authenticated && (!m_account || !m_account->authorize(request, "write_notes"))) {
        setPublicationError(tr("Sign in to OpenStreetMap to publish this draft."));
        return false;
    }
    request.setRawHeader("User-Agent", "osmlin");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    // Record the attempt before sending it: a connection loss or app exit can hide a successful upload.
    m_publishingDraftId = id;
    emit publishingChanged();
    setPublicationError({});
    pending->publicationUncertain = true;
    if (!writeDrafts(std::move(drafts))) {
        m_publishingDraftId.clear();
        emit publishingChanged();
        setPublicationError(tr("Could not save the note before publishing. Nothing was sent."));
        return false;
    }

    m_publishResponse.clear();
    m_publishReply = m_network.post(request, QByteArray());
    m_publishReply->setReadBufferSize(64 * 1024);
    connect(m_publishReply, &QNetworkReply::readyRead, this, [this] {
        m_publishResponse.append(m_publishReply->readAll());
        if (m_publishResponse.size() > maxBytes)
            m_publishReply->abort();
    });
    connect(m_publishReply, &QNetworkReply::finished, this, [this, attempt] {
        auto *reply = std::exchange(m_publishReply, nullptr);
        m_publishResponse.append(reply->readAll());
        finishPublication(attempt, reply, m_publishResponse);
        reply->deleteLater();
    });
    started = true;
    return true;
}

void OsmNotes::finishPublication(const Note &attempt, QNetworkReply *reply, const QByteArray &response)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto &id = attempt.id;
    const auto &location = attempt.location;
    const bool create = attempt.action == QStringLiteral("CREATE");
    const bool comment = attempt.action == QStringLiteral("MODIFY");
    const bool close = attempt.action == QStringLiteral("DELETE");
    QList<Note> notes;
    const bool confirmed = status == 200 && reply->error() == QNetworkReply::NoError
        && parseNotes(response, notes) && notes.size() == 1 && (create || notes.first().id == id)
        && (comment || notes.first().closed == close)
        && QGeoCoordinate(notes.first().location.y(), notes.first().location.x()).distanceTo(
            QGeoCoordinate(location.y(), location.x())) < 1;
    QString publishedId;
    auto drafts = m_drafts;
    if (confirmed) {
        m_lastPublished = std::move(notes.first());
        for (auto &nearby : m_nearby) {
            if (nearby.id == m_lastPublished->id)
                nearby = *m_lastPublished;
        }
        drafts.removeIf([&id](const Note &note) { return note.id == id; });
        if (writeDrafts(std::move(drafts))) {
            publishedId = m_lastPublished->id;
        } else {
            m_confirmedDrafts.insert(id);
            setPublicationError(tr("Note #%1 was published, but the local draft could not be removed.")
                                    .arg(m_lastPublished->id));
        }
    } else if (status >= 400 && status < 500 && status != 408) {
        if (!attempt.publicationUncertain) {
            for (auto &draft : drafts) {
                if (draft.id == id)
                    draft.publicationUncertain = false;
            }
            writeDrafts(std::move(drafts));
        }
        setPublicationError(tr("OpenStreetMap rejected this attempt (HTTP %1). Your draft was kept.").arg(status));
    } else {
        setPublicationError(tr("Could not confirm publication. Check OpenStreetMap for the note before retrying."));
    }
    const auto publicationError = m_publicationError;
    m_publishingDraftId.clear();
    m_draftLock.unlock();
    emit publishingChanged();
    if (!publishedId.isEmpty())
        emit notePublished(id, publishedId);
    if (confirmed && m_nearbyEnabled)
        refresh();
    emit publicationFinished(id, confirmed, !publishedId.isEmpty(), publicationError);
}

void OsmNotes::setViewport(const QGeoRectangle &bounds, int zoom)
{
    if (bounds == m_viewport && zoom == m_zoom)
        return;
    m_viewport = bounds;
    m_zoom = zoom;
    if (m_nearbyEnabled)
        requestNearby();
}

void OsmNotes::refresh()
{
    m_cachedBounds = {};
    m_refreshPending = m_loading;
    requestNearby();
}

void OsmNotes::clearNearby()
{
    if (auto *reply = std::exchange(m_reply, nullptr)) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_cachedBounds = {};
    m_requestParts.clear();
    m_requestedNotes.clear();
    m_refreshPending = false;
    if (std::exchange(m_loading, false))
        emit loadingChanged();
    if (!m_nearby.isEmpty()) {
        m_nearby.clear();
        emit notesChanged();
    }
}

void OsmNotes::requestNearby()
{
    if (!m_nearbyEnabled || m_zoom < MinimumNearbyZoom || m_viewport.isEmpty()) {
        clearNearby();
        return;
    }
    if (m_loading || (m_cachedBounds.contains(m_viewport) && qAbs(m_zoom - m_cachedZoom) <= 1))
        return;

    auto bounds = m_viewport;
    bounds.setWidth(bounds.width() * 2);
    bounds.setHeight(bounds.height() * 2);
    if (bounds.width() * bounds.height() > 25)
        bounds = m_viewport;
    if (bounds.width() * bounds.height() > 25)
        return;

    m_requestBounds = bounds;
    m_requestZoom = m_zoom;
    m_requestParts = {bounds};
    if (bounds.topLeft().longitude() > bounds.bottomRight().longitude()) {
        m_requestParts = {
            QGeoRectangle(bounds.topLeft(), {bounds.bottomRight().latitude(), 180}),
            QGeoRectangle({bounds.topLeft().latitude(), -180}, bounds.bottomRight())
        };
    }
    m_requestedNotes.clear();
    m_loading = true;
    setError({});
    emit loadingChanged();
    requestPart();
}

void OsmNotes::requestPart()
{
    auto url = m_endpoint;
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("bbox"), bboxQuery(m_requestParts.takeFirst()));
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "osmlin");
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_response.clear();
    m_responseTooLarge = false;
    m_reply = m_network.get(request);
    m_reply->setReadBufferSize(64 * 1024);
    const auto read = [this] {
        m_response.append(m_reply->readAll());
        if (m_response.size() > maxBytes) {
            m_responseTooLarge = true;
            m_reply->abort();
        }
    };
    connect(m_reply, &QNetworkReply::readyRead, this, read);
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        auto *reply = std::exchange(m_reply, nullptr);
        m_response.append(reply->readAll());
        reply->deleteLater();
        if (m_responseTooLarge || reply->error() != QNetworkReply::NoError
            || !parseNotes(m_response, m_requestedNotes)) {
            finishRequest(tr("Could not load nearby OpenStreetMap notes."));
        } else if (!m_requestParts.isEmpty()) {
            requestPart();
        } else {
            finishRequest({});
        }
    });
}

void OsmNotes::finishRequest(const QString &error)
{
    m_loading = false;
    m_cachedBounds = m_requestBounds;
    m_cachedZoom = m_requestZoom;
    if (error.isEmpty())
        m_nearby = std::move(m_requestedNotes);
    else
        m_nearby.clear();
    setError(error);
    emit notesChanged();
    emit loadingChanged();
    if (std::exchange(m_refreshPending, false))
        m_cachedBounds = {};
    requestNearby();
}

bool OsmNotes::parseNotes(const QByteArray &xml, QList<Note> &notes)
{
    if (xml.size() > maxBytes)
        return false;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd() && !reader.isStartElement()) {
        if (reader.readNext() == QXmlStreamReader::DTD)
            return false;
    }
    if (reader.name() != QStringLiteral("osm"))
        return false;
    while (reader.readNextStartElement()) {
        if (reader.name() != QStringLiteral("note")) {
            reader.skipCurrentElement();
            continue;
        }
        bool lonOk = false;
        bool latOk = false;
        const auto lon = reader.attributes().value(QStringLiteral("lon")).toDouble(&lonOk);
        const auto lat = reader.attributes().value(QStringLiteral("lat")).toDouble(&latOk);
        Note note;
        note.location = {lon, lat};
        QString status;
        while (reader.readNextStartElement()) {
            if (reader.name() == QStringLiteral("id")) {
                note.id = reader.readElementText().trimmed();
            } else if (reader.name() == QStringLiteral("status")) {
                status = reader.readElementText().trimmed();
            } else if (reader.name() == QStringLiteral("comments")) {
                while (reader.readNextStartElement()) {
                    if (reader.name() != QStringLiteral("comment")) {
                        reader.skipCurrentElement();
                        continue;
                    }
                    QVariantMap comment;
                    while (reader.readNextStartElement()) {
                        const auto key = reader.name().toString();
                        if (key == QStringLiteral("user") || key == QStringLiteral("date") || key == QStringLiteral("text"))
                            comment.insert(key, reader.readElementText());
                        else
                            reader.skipCurrentElement();
                    }
                    note.comments.append(std::move(comment));
                }
            } else {
                reader.skipCurrentElement();
            }
        }
        note.closed = status == QStringLiteral("closed");
        if (lonOk && latOk && QGeoCoordinate(lat, lon).isValid() && note.id.toLongLong() > 0
            && (note.closed || status == QStringLiteral("open"))
            && std::none_of(notes.cbegin(), notes.cend(), [&note](const Note &other) { return other.id == note.id; }))
            notes.append(std::move(note));
    }
    while (!reader.atEnd())
        reader.readNext();
    return !reader.hasError();
}
