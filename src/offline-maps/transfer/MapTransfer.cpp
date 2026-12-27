#include "MapTransfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QNetworkReply>
#include <QPointer>
#include <QtConcurrentRun>
#include <algorithm>
#include <limits>

MapTransfer::MapTransfer(Callbacks callbacks)
    : m_callbacks(std::move(callbacks)), m_network(std::make_shared<QNetworkAccessManager>())
{
    m_network->setTransferTimeout(30000);
    connect(&m_installer, &QFutureWatcher<QString>::finished, this, [this] {
        QPointer<MapTransfer> guard(this);
        auto error = m_installer.result();
        if (m_cancelled)
            error.clear();
        if (m_weatherPending) {
            const auto finishWeather = m_callbacks.finishWeather;
            finishWeather(error.isEmpty() && !m_cancelled);
            if (!guard)
                return;
            m_weatherPending = false;
        }
        if (error.isEmpty() && !m_cancelled) {
            const auto installed = m_callbacks.installed;
            const auto entry = m_entry;
            installed(entry);
            if (!guard)
                return;
        }
        finishDownload(error);
    });
}

MapTransfer::~MapTransfer()
{
    shutdown();
}

void MapTransfer::shutdown()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply = nullptr;
    }
    m_installer.waitForFinished();
}

void MapTransfer::fetchIndex(const QUrl &url,
                             std::function<void(QByteArray, QUrl, QString, bool)> finished)
{
    m_error.clear();
    m_indexBytes.clear();
    m_cancelled = false;
    m_reply = m_network->get(QNetworkRequest(url));
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        m_indexBytes += m_reply->readAll();
        if (m_indexBytes.size() > 8 * 1024 * 1024) {
            m_error = QCoreApplication::translate("MapDownloads", "The map catalog is too large.");
            m_reply->abort();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, finished = std::move(finished)] {
        const auto notify = finished;
        if (m_cancelled) {
            notify({}, {}, {}, true);
            return;
        }
        if (m_reply->error() != QNetworkReply::NoError) {
            notify({}, {}, m_error.isEmpty() ? m_reply->errorString() : m_error, false);
            return;
        }
        m_indexBytes += m_reply->readAll();
        if (m_indexBytes.size() > 8 * 1024 * 1024) {
            notify({}, {}, QCoreApplication::translate("MapDownloads", "The map catalog is too large."), false);
            return;
        }
        notify(m_indexBytes, m_reply->url(), {}, false);
    });
}

qint64 MapTransfer::expandedSeriesSize(const QList<MapCatalog::Entry> &entries)
{
    qint64 total = 0;
    constexpr auto maximum = std::numeric_limits<qint64>::max();
    for (const auto &entry : entries) {
        const auto size = std::max<qint64>(0, entry.installedSize);
        total = size > maximum - total ? maximum : total + size;
    }
    return total;
}

bool MapTransfer::exceedsSeriesSpaceLimit(qint64 expandedSize, qint64 available)
{
    // Android limits the expanded live series to 40% of available space.
    return available > 0 && expandedSize > (available / 5 * 2 + available % 5 * 2 / 5);
}

bool MapTransfer::start(const QUrl &url, const MapCatalog::Entry &entry, const QString &directory)
{
    m_entry = entry;
    m_archive = std::make_unique<QTemporaryFile>(QDir(directory).filePath(QStringLiteral(".map-XXXXXX")));
    if (!m_archive->open()) {
        finishDownload(m_archive->errorString());
        return false;
    }
    m_error.clear();
    m_callbacks.downloading();
    m_reply = m_network->get(QNetworkRequest(url));
    connect(m_reply, &QNetworkReply::readyRead, this, &MapTransfer::consumeDownload);
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (m_reply) {
            const auto progress = m_callbacks.progress;
            progress(total > 0 ? qreal(received) / total : -1);
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, directory] {
        QPointer<MapTransfer> guard(this);
        const QPointer<QNetworkReply> reply(m_reply);
        if (!m_cancelled && m_error.isEmpty() && m_reply->error() == QNetworkReply::NoError)
            consumeDownload();
        if (!guard || !reply || m_reply != reply)
            return;
        if (m_cancelled || m_reply->error() != QNetworkReply::NoError || !m_error.isEmpty()) {
            finishDownload(m_cancelled ? QString() : (m_error.isEmpty() ? m_reply->errorString() : m_error));
            return;
        }
        if (m_entry.incremental && m_archive->size() != m_entry.downloadSize) {
            finishDownload(QCoreApplication::translate("MapDownloads", "The live update download is incomplete."));
            return;
        }
        if (!m_archive->flush()) {
            finishDownload(m_archive->errorString());
            return;
        }
        m_reply->deleteLater();
        m_reply = nullptr;
        m_archive->close();
        m_callbacks.installing();
        m_installControl = std::make_shared<MapCatalog::InstallControl>();
        m_installControl->protectTrack = m_entry.type == MapCatalog::Type::Gpx;
        if (m_entry.type == MapCatalog::Type::Weather && m_callbacks.beginWeather) {
            const auto beginWeather = m_callbacks.beginWeather;
            auto validator = beginWeather();
            if (!guard)
                return;
            m_installControl->validateStaged = std::move(validator);
            m_weatherPending = bool(m_installControl->validateStaged);
        }
        m_installer.setFuture(QtConcurrent::run(MapCatalog::installArchive,
            m_archive->fileName(), m_entry, directory, m_installControl));
        const auto changed = m_callbacks.changed;
        changed();
    });
    return true;
}

void MapTransfer::consumeDownload()
{
    if (m_cancelled || !m_error.isEmpty())
        return;
    const auto bytes = m_reply->readAll();
    if (m_entry.downloadSize > 0 && bytes.size() > m_entry.downloadSize - m_archive->size())
        m_error = QCoreApplication::translate("MapDownloads", "The download is larger than advertised.");
    else if (m_archive->write(bytes) != bytes.size())
        m_error = m_archive->errorString();
    if (!m_error.isEmpty() && !m_reply->isFinished())
        m_reply->abort();
}

void MapTransfer::cancel()
{
    if (m_reply) {
        m_cancelled = true;
        m_queue.clear();
        // A direct completion callback can destroy this transfer from abort().
        // Keep the manager and its reply alive until abort returns.
        const auto network = m_network;
        m_reply->abort();
    } else if (m_installControl && m_installControl->cancel()) {
        m_cancelled = true;
        m_queue.clear();
        const auto changed = m_callbacks.changed;
        changed();
    }
}

void MapTransfer::clear()
{
    if (m_reply) {
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_archive.reset();
}

void MapTransfer::finishDownload(QString error)
{
    m_installControl.reset();
    clear();
    finishEntry(std::move(error));
}

void MapTransfer::finishEntry(QString error)
{
    if (!error.isEmpty() && m_entry.incremental)
        m_queue.clear();
    QPointer<MapTransfer> guard(this);
    const auto finished = m_callbacks.finished;
    finished(std::move(error));
    if (!guard)
        return;
    if (!m_queue.isEmpty()) {
        const auto entry = m_queue.takeFirst();
        const auto next = m_callbacks.next;
        next(entry, m_queueRevision);
        return;
    }
    m_queueRevision = 0;
    const auto completed = m_callbacks.completed;
    completed();
}

void MapTransfer::startQueue(QList<MapCatalog::Entry> entries, quint64 revision)
{
    m_queue = std::move(entries);
    m_queueRevision = revision;
    if (!m_queue.isEmpty()) {
        const auto entry = m_queue.takeFirst();
        const auto next = m_callbacks.next;
        next(entry, m_queueRevision);
    }
}

void MapTransfer::removeQueuedOwner(const QString &owner)
{
    const auto prefix = QStringLiteral("plugin:") + owner + u'/';
    m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(), [&prefix](const auto &entry) {
        return entry.regionId.startsWith(prefix);
    }), m_queue.end());
}
