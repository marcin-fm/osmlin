#include "OsmGpxUpload.h"

#include "backup/CloudGpx.h"
#include "tracks/Tracks.h"

#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QNetworkReply>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>
#include <utility>

namespace {
const auto visibilityKey = QStringLiteral("openStreetMap/traceVisibility");
const auto queueKey = QStringLiteral("openStreetMap/traceUploads");
constexpr qsizetype responseLimit = 4096;

bool validVisibility(const QString &visibility)
{
    return visibility == u"identifiable" || visibility == u"trackable";
}

QHttpPart textPart(const QString &name, const QString &text)
{
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"%1\"").arg(name));
    part.setBody(text.toUtf8());
    return part;
}
}

OsmGpxUpload::OsmGpxUpload(Tracks &tracks, OsmAccount &account, QSettings &settings, QUrl endpoint)
    : m_tracks(tracks), m_account(account), m_settings(settings), m_endpoint(std::move(endpoint))
{
    const auto saved = settings.value(visibilityKey).toString();
    m_visibility = validVisibility(saved) ? saved : QStringLiteral("identifiable");
    m_savedUploads = settings.value(queueKey).toList();
}

bool OsmGpxUpload::saveQueue(const QVariantList &entries)
{
    m_settings.setValue(queueKey, entries);
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        m_status = tr("Could not save the upload queue. Nothing else was sent.");
        emit changed();
        return false;
    }
    m_savedUploads = entries;
    emit changed();
    return true;
}

QVariantMap OsmGpxUpload::saved(const QString &file) const
{
    for (const auto &item : m_savedUploads) {
        const auto entry = item.toMap();
        if (entry.value(QStringLiteral("file")).toString() == file)
            return entry;
    }
    return {};
}

bool OsmGpxUpload::updateSaved(const QString &file, const QString &state, const QString &error)
{
    auto entries = m_savedUploads;
    for (auto &item : entries) {
        auto entry = item.toMap();
        if (entry.value(QStringLiteral("file")).toString() == file) {
            entry.insert(QStringLiteral("state"), state);
            entry.insert(QStringLiteral("error"), error);
            item = entry;
            return saveQueue(entries);
        }
    }
    return false;
}

bool OsmGpxUpload::dismissSaved(const QString &file)
{
    if (m_uploading)
        return false;
    auto entries = m_savedUploads;
    const auto oldSize = entries.size();
    entries.removeIf([&file](const QVariant &entry) { return entry.toMap().value(QStringLiteral("file")).toString() == file; });
    return oldSize != entries.size() && saveQueue(entries);
}

bool OsmGpxUpload::retrySaved(const QString &file, bool checkedPrevious)
{
    const auto entry = saved(file);
    if (m_uploading || entry.isEmpty()
        || (entry.value(QStringLiteral("state")).toString() == u"uncertain" && !checkedPrevious))
        return false;
    // Remove only after the new queue has been validated and durably recorded.
    const auto old = m_savedUploads;
    auto rest = old;
    rest.removeIf([&file](const QVariant &item) { return item.toMap().value(QStringLiteral("file")).toString() == file; });
    m_savedUploads = rest;
    m_retryUncertain = entry.value(QStringLiteral("state")).toString() == u"uncertain";
    const bool started = upload({file}, entry.value(QStringLiteral("description")).toString(),
                                entry.value(QStringLiteral("tags")).toString(),
                                entry.value(QStringLiteral("visibility")).toString());
    m_retryUncertain = false;
    if (!started)
        m_savedUploads = old;
    return started;
}

QString OsmGpxUpload::defaultActivity(const QStringList &files) const
{
    for (const auto &file : files) {
        const auto activity = m_tracks.activity(m_tracks.rowForFile(file));
        if (!activity.isEmpty())
            return activity;
    }
    return {};
}

bool OsmGpxUpload::upload(const QStringList &files, const QString &description, const QString &tags,
                          const QString &visibility)
{
    if (m_uploading)
        return false;
    m_status.clear();
    m_failures.clear();
    QNetworkRequest authorization;
    if (!m_account.authorize(authorization, "write_gpx") || files.isEmpty() || description.size() > 255
        || tags.size() > 255 || !validVisibility(visibility)) {
        m_status = tr("Select saved tracks, enter valid upload details, and sign in to OpenStreetMap.");
        emit changed();
        return false;
    }
    m_pending = files;
    m_pending.removeDuplicates();
    m_pending.removeAll(QString());
    if (m_pending.isEmpty()) {
        m_status = tr("Select at least one saved track.");
        emit changed();
        return false;
    }
    for (const auto &file : std::as_const(m_pending)) {
        if (!saved(file).isEmpty()) {
            m_status = tr("A saved upload already exists for %1. Retry or dismiss it first.").arg(file);
            emit changed();
            return false;
        }
    }
    m_defaultActivity = defaultActivity(m_pending);
    m_description = description.trimmed();
    m_tags.clear();
    for (const auto &tag : tags.split(u',', Qt::SkipEmptyParts)) {
        const auto trimmed = tag.trimmed();
        if (!trimmed.isEmpty())
            m_tags.append(trimmed);
    }
    m_tags.removeDuplicates();
    auto entries = m_savedUploads;
    for (const auto &file : std::as_const(m_pending))
        entries.append(QVariantMap{{QStringLiteral("file"), file},
                                   {QStringLiteral("description"), m_description},
                                   {QStringLiteral("tags"), tags},
                                   {QStringLiteral("visibility"), visibility},
                                   {QStringLiteral("state"), m_retryUncertain ? QStringLiteral("uncertain")
                                                                               : QStringLiteral("pending")}});
    if (!saveQueue(entries))
        return false;
    m_total = m_pending.size();
    m_uploaded = 0;
    m_uploading = true;
    if (m_visibility != visibility) {
        m_visibility = visibility;
        m_settings.setValue(visibilityKey, m_visibility);
        emit visibilityChanged();
    }
    next();
    return true;
}

void OsmGpxUpload::next()
{
    if (m_pending.isEmpty()) {
        m_uploading = false;
        m_status = tr("%1 of %2 tracks uploaded to OpenStreetMap.").arg(m_uploaded).arg(m_total);
        emit changed();
        return;
    }

    m_current = m_pending.takeFirst();
    m_status = tr("Uploading track %1 of %2…").arg(m_total - m_pending.size()).arg(m_total);
    emit changed();
    QNetworkRequest request(m_endpoint);
    if (!m_account.authorize(request, "write_gpx")) {
        finishItem(tr("Sign in again before uploading the remaining tracks."));
        return;
    }

    const QTemporaryDir staging;
    const auto path = staging.filePath(QStringLiteral("trace.gpx"));
    if (!staging.isValid() || !m_tracks.exportGpx(m_current, QUrl::fromLocalFile(path))) {
        finishItem(tr("Could not read the saved GPX track."));
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > CloudGpx::downloadLimit) {
        finishItem(tr("The GPX file is empty, unreadable, or too large."));
        return;
    }
    const auto data = file.read(CloudGpx::downloadLimit + 1);
    const auto gzip = data.size() == file.size() ? CloudGpx::encodeGzip(data) : QByteArray();
    if (gzip.isEmpty()) {
        finishItem(tr("Could not compress the GPX track."));
        return;
    }

    auto tags = m_tags;
    if (!m_defaultActivity.isEmpty() && tags.contains(m_defaultActivity)) {
        const auto activity = m_tracks.activity(m_tracks.rowForFile(m_current));
        tags[tags.indexOf(m_defaultActivity)] = activity;
        tags.removeAll(QString());
        tags.removeDuplicates();
    }
    const QFileInfo track(m_current);
    const auto description = m_description.isEmpty() ? track.completeBaseName() : m_description;
    auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    form->append(textPart(QStringLiteral("description"), description));
    form->append(textPart(QStringLiteral("tags"), tags.join(QStringLiteral(", "))));
    form->append(textPart(QStringLiteral("visibility"), m_visibility));
    auto filename = track.fileName();
    for (qsizetype i = 0; i < filename.size(); ++i) {
        const auto ch = filename.at(i);
        if (ch == u'"' || ch == u'\\' || ch.category() == QChar::Other_Control)
            filename[i] = u'_';
    }
    QHttpPart trace;
    trace.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=\"" + filename.toUtf8() + ".gz\"");
    trace.setRawHeader("Content-Type", "application/gzip");
    trace.setBody(gzip);
    form->append(trace);

    request.setRawHeader("User-Agent", "osmlin");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    const bool previouslyUncertain = saved(m_current).value(QStringLiteral("state")).toString() == u"uncertain";
    if (!updateSaved(m_current, QStringLiteral("uncertain"))) {
        m_pending.clear();
        m_uploading = false;
        emit changed();
        delete form;
        return;
    }
    auto *reply = m_network.post(request, form);
    form->setParent(reply);
    const auto response = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, response] {
        response->append(reply->readAll());
        if (response->size() > responseLimit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, response, previouslyUncertain] {
        response->append(reply->readAll());
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool validId = false;
        const auto id = response->trimmed().toLongLong(&validId);
        const bool sent = reply->error() == QNetworkReply::NoError && status == 200
            && response->size() <= responseLimit && validId && id > 0;
        reply->deleteLater();
        if (sent) {
            finishItem();
        } else if (status >= 400 && status < 500 && status != 408) {
            if (!previouslyUncertain)
                updateSaved(m_current, QStringLiteral("failed"), tr("HTTP %1").arg(status));
            finishItem(tr("OpenStreetMap rejected this trace (HTTP %1).").arg(status));
        } else {
            finishItem(tr("Could not confirm upload. Check your OpenStreetMap traces before retrying."));
        }
    });
}

void OsmGpxUpload::finishItem(const QString &error)
{
    if (error.isEmpty()) {
        ++m_uploaded;
        auto entries = m_savedUploads;
        entries.removeIf([this](const QVariant &entry) { return entry.toMap().value(QStringLiteral("file")).toString() == m_current; });
        if (!saveQueue(entries)) {
            m_pending.clear();
            m_uploading = false;
            emit changed();
            return;
        }
    } else {
        if (saved(m_current).value(QStringLiteral("state")).toString() == u"pending")
            updateSaved(m_current, QStringLiteral("failed"), error);
        m_failures.append(tr("%1: %2").arg(m_current, error));
    }
    QTimer::singleShot(0, this, &OsmGpxUpload::next);
}
