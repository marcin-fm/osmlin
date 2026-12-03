#pragma once

#include <QFutureWatcher>
#include <QPointF>
#include <QTimer>
#include <QSet>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <memory>
#include <functional>

class QSettings;
class QNetworkAccessManager;
class QNetworkReply;
class Tracks;
Q_MOC_INCLUDE("tracks/Tracks.h")
namespace OsmAnd { class GpxDocument; class SimpleQueryController; }

class TravelGuide : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QList<QUrl> books READ books NOTIFY booksChanged FINAL)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged FINAL)
    Q_PROPERTY(QVariantList saved READ saved NOTIFY savedChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(int imageDownloadPolicy READ imageDownloadPolicy WRITE setImageDownloadPolicy NOTIFY imageDownloadPolicyChanged FINAL)

public:
    explicit TravelGuide(QSettings &settings, QObject *parent = nullptr);
    ~TravelGuide() override;

    QList<QUrl> books() const;
    QVariantList results() const;
    QVariantList saved() const;
    QString error() const;
    bool busy() const;
    int imageDownloadPolicy() const;
    void setImageDownloadPolicy(int policy);
    void setImageWifiProvider(std::function<bool()> provider);
    void setImageCacheDirectory(const QString &path);
    void setImageFixtureOrigin(const QUrl &origin);
    Q_INVOKABLE QUrl cachedArticleImage(const QString &source);
    Q_INVOKABLE bool addBook(const QUrl &file);
    Q_INVOKABLE void removeBook(const QUrl &file);
    Q_INVOKABLE void search(const QString &query, const QPointF &center);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void setSaved(const QVariantMap &article, bool saved);
    Q_INVOKABLE void resolveArticleLink(const QUrl &url);
    Q_INVOKABLE QVariantMap linkTarget(const QUrl &url) const;
    Q_INVOKABLE bool loadArticleTrack(const QVariantMap &article, const QString &language);
    Q_INVOKABLE int saveArticleTrack(Tracks *tracks, const QString &title);
    Q_INVOKABLE QVariantMap articleTrackWaypoint(const QPointF &location) const;

    static QVariantMap fromTags(const QHash<QString, QString> &tags, const QHash<QString, QString> &names,
                                const QString &title, const QString &language, const QPointF &location);

signals:
    void booksChanged();
    void resultsChanged();
    void savedChanged();
    void errorChanged();
    void busyChanged();
    void articleLinkResolved(const QUrl &url, const QVariantMap &article);
    void articleTrackLoaded(const QString &id, const QString &language, bool available);
    void imageDownloadPolicyChanged();
    void articleImageChanged(const QString &source);

private:
    void startSearch();
    void setBusy(bool busy);
    void setError(QString error);
    void storeBooks();
    QVariantMap savedArticleForLink(const QUrl &url) const;
    void finishSavedTrack(QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher);
    void finishSavedTracks();

    struct SavedTrackJob {
        QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher;
        QString id;
        QString language;
        quint64 generation;
    };

    QSettings &m_settings;
    QNetworkAccessManager *m_imageNetwork = nullptr;
    QHash<QString, QNetworkReply *> m_imageRequests;
    QSet<QString> m_failedImages;
    QString m_imageCacheDirectory;
    QUrl m_imageFixtureOrigin;
    std::function<bool()> m_imageWifiConnected;
    QList<QUrl> m_books;
    QVariantList m_results;
    QVariantList m_saved;
    QHash<QString, quint64> m_saveGeneration;
    QList<SavedTrackJob> m_savedTrackJobs;
    QString m_error;
    QString m_query;
    QPointF m_center;
    bool m_busy = false;
    bool m_queued = false;
    QTimer m_debounce;
    QFutureWatcher<QVariantList> m_worker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_controller;
    QUrl m_articleLink;
    QFutureWatcher<QVariantList> m_linkWorker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_linkController;
    QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> m_trackWorker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_trackController;
    std::shared_ptr<OsmAnd::GpxDocument> m_articleTrack;
    QString m_trackArticle;
    QString m_trackLanguage;
};
