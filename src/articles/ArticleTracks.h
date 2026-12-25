#pragma once

#include <QFutureWatcher>
#include <QPointF>
#include <QUrl>
#include <QVariantMap>
#include <functional>
#include <memory>

class QSettings;
class Tracks;
namespace OsmAnd { class GpxDocument; class SimpleQueryController; }

// Owns active article tracks and the jobs that persist saved-article snapshots.
class ArticleTracks : public QObject
{
public:
    ArticleTracks(QSettings &settings, QList<QUrl> &books, QVariantList &saved,
                  std::function<void()> savedChanged, std::function<void(QString)> error,
                  std::function<void(QString, QString, bool)> loaded, QObject *parent);
    void snapshot(const QVariantMap &article, const QString &id);
    void invalidate(const QString &id);
    void finishSavedTracks();
    void abortActive();
    void waitForActive();
    bool loadArticleTrack(const QVariantMap &article, const QString &language);
    int saveArticleTrack(Tracks *tracks, const QString &title);
    QVariantMap articleTrackWaypoint(const QPointF &location) const;

private:
    void finishSavedTrack(QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher);
    struct SavedTrackJob {
        QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> *watcher;
        QString id;
        QString language;
        quint64 generation;
    };
    QSettings &m_settings;
    QList<QUrl> &m_books;
    QVariantList &m_saved;
    std::function<void()> m_savedChanged;
    std::function<void(QString)> m_error;
    std::function<void(QString, QString, bool)> m_loaded;
    QHash<QString, quint64> m_saveGeneration;
    QList<SavedTrackJob> m_savedTrackJobs;
    QFutureWatcher<std::shared_ptr<OsmAnd::GpxDocument>> m_trackWorker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_trackController;
    std::shared_ptr<OsmAnd::GpxDocument> m_articleTrack;
    QString m_trackArticle;
    QString m_trackLanguage;
};
