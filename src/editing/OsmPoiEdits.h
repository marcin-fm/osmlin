#pragma once

#include "OsmAccount.h"

#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QPointF>
#include <QSqlDatabase>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

#include <functional>

namespace OsmAnd { class Amenity; }

// Node drafts and changesets, following Android's OpenstreetmapLocalUtil and OpenstreetmapRemoteUtil.
class OsmPoiEdits : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(QVariantList drafts READ drafts NOTIFY draftsChanged FINAL)
    Q_PROPERTY(QVariantList types READ types CONSTANT FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(OsmAccount *account READ account CONSTANT FINAL)
    Q_PROPERTY(QString publishingId READ publishingId NOTIFY publicationChanged FINAL)
    Q_PROPERTY(QString publicationStatus READ publicationStatus NOTIFY publicationChanged FINAL)
    Q_PROPERTY(QVariantMap conflict READ conflict NOTIFY publicationChanged FINAL)

public:
    explicit OsmPoiEdits(const QString &path, OsmAccount *account = nullptr,
                         QUrl api = QUrl(QStringLiteral("https://api.openstreetmap.org/api/0.6/")));
    ~OsmPoiEdits() override;

    QVariantList drafts() const { return m_drafts; }
    QVariantList types() const;
    QString error() const { return m_error; }
    OsmAccount *account() const { return m_account; }
    QString publishingId() const { return m_publish.draft.value(QStringLiteral("id")).toString(); }
    QString publicationStatus() const { return m_publicationStatus; }
    QVariantMap conflict() const { return m_conflict; }

    static QVariantMap describe(const OsmAnd::Amenity &poi);
    static QVariantMap details(const OsmAnd::Amenity &poi);
    static QUrl contactUrl(const QString &kind, const QString &value);
    static bool matchesName(const OsmAnd::Amenity &poi, const QString &query, const QString &typeName = {});
    static QString matchedAlternateName(const OsmAnd::Amenity &poi, const QString &title,
                                        const QString &query, bool complete);
    Q_INVOKABLE QVariantMap draft(const QString &id) const;
    Q_INVOKABLE QVariantMap typeTags(const QString &type) const;
    Q_INVOKABLE bool save(const QVariantMap &source, const QVariantMap &tags);
    Q_INVOKABLE bool markDeleted(const QVariantMap &source);
    Q_INVOKABLE bool discard(const QString &id);
    Q_INVOKABLE bool exportChanges(const QUrl &destination);
    Q_INVOKABLE bool exportBackup(const QUrl &destination);
    Q_INVOKABLE bool publish(const QString &id, const QString &comment, bool checkedPreviousAttempt);
    bool publishIfUnchanged(const QString &id, const QString &comment, const QVariantMap &expected);
    Q_INVOKABLE bool resolveConflict(bool keepLocal);

signals:
    void draftsChanged();
    void errorChanged();
    void publicationChanged();
    // A confirmed remote publication can still leave a local draft if removal fails.
    void publicationFinished(const QString &draftId, bool remoteConfirmed, bool localRemoved, const QString &error);

private:
    bool publishChecked(const QString &id, const QString &comment, bool checkedPreviousAttempt,
                        const QVariantMap *expected);
    bool store(const QVariantMap &source, const QVariantMap &tags, bool deleting);
    bool load();
    bool fail(const QString &message);
    void setError(const QString &message);
    bool setUncertain(bool uncertain);
    void openChangeset(const QString &comment);
    void uploadChange();
    void closeChangeset(QString message, bool published = false);
    void finishPublish(const QString &message, bool published);
    void request(const QByteArray &method, const QString &path, const QByteArray &body,
                 std::function<void(int, const QByteArray &)> finished);

    struct Publication {
        QVariantMap draft;
        QVariantMap tags;
        QPointF location;
        QNetworkRequest request;
        qint64 version = 0;
        qint64 changeset = 0;
    };

    QSqlDatabase m_database;
    QVariantList m_drafts;
    QString m_error;
    bool m_ready = false;
    OsmAccount *m_account;
    QUrl m_api;
    QNetworkAccessManager m_network;
    QLockFile m_publishLock;
    Publication m_publish;
    QString m_publicationStatus;
    QVariantMap m_conflict;
};
