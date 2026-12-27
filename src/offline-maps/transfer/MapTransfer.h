#pragma once

#include "../MapCatalog.h"

#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTemporaryFile>

class QNetworkReply;

// Owns the single catalog/transfer request and its archive installer.
// Callbacks run synchronously on the owning thread, including during abort.
class MapTransfer : public QObject
{
public:
    using Validator = std::function<QString(const QString &)>;
    struct Callbacks {
        std::function<void()> changed;
        std::function<void()> downloading;
        std::function<void(qreal)> progress;
        std::function<void()> installing;
        std::function<Validator()> beginWeather;
        std::function<void(bool)> finishWeather;
        std::function<void(const MapCatalog::Entry &)> installed;
        std::function<void(QString)> finished;
        std::function<void(const MapCatalog::Entry &, quint64)> next;
        std::function<void()> completed;
    };

    explicit MapTransfer(Callbacks callbacks);
    ~MapTransfer() override;
    void shutdown();

    void fetchIndex(const QUrl &url,
                    std::function<void(QByteArray, QUrl, QString, bool)> finished);
    static qint64 expandedSeriesSize(const QList<MapCatalog::Entry> &entries);
    static bool exceedsSeriesSpaceLimit(qint64 expandedSize, qint64 available);
    bool start(const QUrl &url, const MapCatalog::Entry &entry, const QString &directory);
    void cancel();
    void clear();
    bool canCancel() const { return (m_reply || m_installControl) && !m_cancelled; }
    bool cancelled() const { return m_cancelled; }
    void resetCancellation() { m_cancelled = false; }
    bool transferring() const { return (m_reply && m_archive) || m_installControl; }
    const MapCatalog::Entry &entry() const { return m_entry; }
    void prepareEntry(const MapCatalog::Entry &entry) { m_entry = entry; m_cancelled = false; }
    void startQueue(QList<MapCatalog::Entry> entries, quint64 revision = 0);
    void clearQueue() { m_queue.clear(); }
    void removeQueuedOwner(const QString &owner);
    void finishEntry(QString error = {});

private:
    void consumeDownload();
    void finishDownload(QString error = {});

    Callbacks m_callbacks;
    std::shared_ptr<QNetworkAccessManager> m_network;
    QNetworkReply *m_reply = nullptr;
    QFutureWatcher<QString> m_installer;
    std::shared_ptr<MapCatalog::InstallControl> m_installControl;
    std::unique_ptr<QTemporaryFile> m_archive;
    MapCatalog::Entry m_entry;
    QByteArray m_indexBytes;
    QString m_error;
    bool m_cancelled = false;
    bool m_weatherPending = false;
    QList<MapCatalog::Entry> m_queue;
    quint64 m_queueRevision = 0;
};
