#pragma once

#include "OsmAccount.h"

#include <QGeoRectangle>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QVariantList>
#include <QtQmlIntegration>

#include <optional>

class QNetworkReply;
class QSettings;

class OsmNotes : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool nearbyEnabled READ nearbyEnabled WRITE setNearbyEnabled NOTIFY preferencesChanged FINAL)
    Q_PROPERTY(bool showClosed READ showClosed WRITE setShowClosed NOTIFY preferencesChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QVariantList drafts READ drafts NOTIFY notesChanged FINAL)
    Q_PROPERTY(QString publishingDraftId READ publishingDraftId NOTIFY publishingChanged FINAL)
    Q_PROPERTY(QString publicationError READ publicationError NOTIFY publicationErrorChanged FINAL)
    Q_PROPERTY(OsmAccount *account READ account CONSTANT FINAL)

public:
    static constexpr int MinimumNearbyZoom = 8;

    struct Pin {
        QString id;
        QPointF location;
        bool closed;
        bool draft;
        bool operator==(const Pin &other) const;
    };

    OsmNotes(QString path, QSettings &settings,
             QUrl endpoint = QUrl(QStringLiteral("https://api.openstreetmap.org/api/0.6/notes")),
             OsmAccount *account = nullptr);
    ~OsmNotes() override;

    bool nearbyEnabled() const;
    void setNearbyEnabled(bool enabled);
    bool showClosed() const;
    void setShowClosed(bool enabled);
    bool loading() const;
    QString error() const;
    QString publishingDraftId() const;
    QString publicationError() const;
    OsmAccount *account() const { return m_account; }
    QVariantList drafts() const;
    QVariantMap draft(const QString &id) const;
    QList<Pin> pins() const;
    void setProfile(const QString &profile);
    void setViewport(const QGeoRectangle &bounds, int zoom);

    Q_INVOKABLE QVariantMap details(const QString &id) const;
    Q_INVOKABLE bool saveDraft(const QString &id, const QPointF &location, const QString &action, const QString &text);
    Q_INVOKABLE bool removeDraft(const QString &id);
    Q_INVOKABLE bool publishNewDraft(const QString &id, bool retryUncertain);
    Q_INVOKABLE bool publishSignedInDraft(const QString &id, bool retryUncertain);
    bool publishIfUnchanged(const QString &id, const QVariantMap &expected, bool authenticated);
    Q_INVOKABLE void refresh();

signals:
    void preferencesChanged();
    void loadingChanged();
    void errorChanged();
    void notesChanged();
    void publishingChanged();
    void publicationErrorChanged();
    void notePublished(const QString &draftId, const QString &noteId);
    // Emitted once for every started network publication, after existing notifications.
    void publicationFinished(const QString &draftId, bool remoteConfirmed, bool localRemoved, const QString &error);

private:
    struct Note {
        QString id;
        QPointF location;
        bool closed = false;
        QVariantList comments;
        QString action;
        QString text;
        bool publicationUncertain = false;
        bool operator==(const Note &other) const
        {
            return id == other.id && location == other.location && closed == other.closed
                && comments == other.comments && action == other.action && text == other.text
                && publicationUncertain == other.publicationUncertain;
        }
    };

    static bool validDraft(const Note &note);
    static bool parseNotes(const QByteArray &xml, QList<Note> &notes);
    static QVariantMap describe(const Note &note);
    QString preferenceKey(const QString &name) const;
    bool loadDrafts();
    bool lockDrafts();
    bool writeDrafts(QList<Note> drafts);
    void setError(const QString &error);
    void setPublicationError(const QString &error);
    bool publishDraft(const QString &id, bool retryUncertain, bool authenticated, const QVariantMap *expected = nullptr);
    void finishPublication(const Note &attempt, QNetworkReply *reply, const QByteArray &response);
    void clearNearby();
    void requestNearby();
    void requestPart();
    void finishRequest(const QString &error);

    const QString m_path;
    QLockFile m_draftLock;
    QSettings &m_settings;
    const QUrl m_endpoint;
    OsmAccount *const m_account;
    QString m_profile;
    bool m_nearbyEnabled = false;
    bool m_showClosed = false;
    bool m_draftsReadable = true;
    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    bool m_loading = false;
    QString m_error;
    QGeoRectangle m_viewport;
    QGeoRectangle m_cachedBounds;
    QGeoRectangle m_requestBounds;
    int m_zoom = 0;
    int m_cachedZoom = 0;
    int m_requestZoom = 0;
    bool m_refreshPending = false;
    QList<QGeoRectangle> m_requestParts;
    QByteArray m_response;
    bool m_responseTooLarge = false;
    QList<Note> m_requestedNotes;
    QList<Note> m_nearby;
    QList<Note> m_drafts;
    QString m_publishingDraftId;
    QString m_publicationError;
    QNetworkReply *m_publishReply = nullptr;
    QByteArray m_publishResponse;
    std::optional<Note> m_lastPublished;
    QSet<QString> m_confirmedDrafts;
};
