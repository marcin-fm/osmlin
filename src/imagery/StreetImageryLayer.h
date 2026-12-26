#pragma once

#include "PanoramaxTile.h"
#include "MapillaryTile.h"

#include <QCache>
#include <QGeoRectangle>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSettings>
#include <QTimer>
#include <QVariantMap>

class ApplicationProfiles;
class QNetworkReply;

class StreetImageryLayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Street imagery is created by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool showOnMap READ showOnMap WRITE setShowOnMap NOTIFY showOnMapChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QDate from READ from NOTIFY filtersChanged)
    Q_PROPERTY(QDate through READ through NOTIFY filtersChanged)
    Q_PROPERTY(bool panoramaOnly READ panoramaOnly NOTIFY filtersChanged)
    Q_PROPERTY(QString contributor READ contributor NOTIFY filtersChanged)
    Q_PROPERTY(QString contributorLabel READ contributorLabel NOTIFY filtersChanged)
    Q_PROPERTY(bool contributorLookupLoading READ contributorLookupLoading NOTIFY contributorLookupChanged)
    Q_PROPERTY(QString contributorLookupError READ contributorLookupError NOTIFY contributorLookupChanged)
    Q_PROPERTY(QString contributorLookupId READ contributorLookupId NOTIFY contributorLookupChanged)
    Q_PROPERTY(QString contributorLookupLabel READ contributorLookupLabel NOTIFY contributorLookupChanged)
    Q_PROPERTY(int cacheBytes READ cacheBytes NOTIFY cacheChanged)
    Q_PROPERTY(int cacheLimit READ cacheLimit CONSTANT)

public:
    enum Provider { PanoramaxProvider, MapillaryProvider };
    Q_ENUM(Provider)

    explicit StreetImageryLayer(QSettings &settings, ApplicationProfiles *profiles = nullptr,
                                const QUrl &tileEndpoint = {}, QObject *parent = nullptr);
    StreetImageryLayer(Provider provider, QSettings &settings, ApplicationProfiles *profiles,
                       const QString &accessToken, const QUrl &tileEndpoint = {}, QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool showOnMap() const { return m_showOnMap; }
    void setShowOnMap(bool show);
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool available() const { return !m_tileEndpoint.isEmpty(); }
    int minimumZoom() const;
    QDate from() const { return m_filters.from; }
    QDate through() const { return m_filters.through; }
    bool panoramaOnly() const { return m_filters.panoramaOnly; }
    QString contributor() const { return m_contributor; }
    QString contributorLabel() const { return m_contributorLabel; }
    bool contributorLookupLoading() const { return bool(m_contributorReply); }
    QString contributorLookupError() const { return m_contributorLookupError; }
    QString contributorLookupId() const { return m_contributorLookupId; }
    QString contributorLookupLabel() const { return m_contributorLookupLabel; }
    int cacheBytes() const { return m_cache.totalCost(); }
    int cacheLimit() const;
    Q_INVOKABLE bool setFilters(const QDate &from, const QDate &through, bool panoramaOnly);
    Q_INVOKABLE bool setContributor(const QString &contributor);
    Q_INVOKABLE bool setContributorWithLabel(const QString &id, const QString &label);
    Q_INVOKABLE void lookupContributor(const QString &name);
    Q_INVOKABLE void cancelContributorLookup();
    Q_INVOKABLE void clearCache();
    Q_INVOKABLE void retry();
    const StreetImagery::Tile &features() const { return m_features; }

    void setViewport(const QGeoRectangle &bounds, int zoom);
    static QUrl viewerUrl(const QString &pictureId);
    Q_INVOKABLE QVariantMap pictureDetails(const QString &pictureId) const;
    Q_INVOKABLE QVariantMap sequenceNeighbor(const QString &pictureId, int direction) const;
    Q_INVOKABLE QString sequenceStatus(const QString &pictureId) const;
    Q_INVOKABLE QUrl photoUrl(const QString &pictureId) const;
    void setPhotoEndpoint(const QUrl &endpoint) { m_photoEndpoint = endpoint; }
    void setSequenceEndpoint(const QUrl &endpoint) { m_sequenceEndpoint = endpoint; }
    void setContributorEndpoint(const QUrl &endpoint) { m_contributorEndpoint = endpoint; }
    Q_INVOKABLE void loadSequence(const QString &pictureId);
    Q_INVOKABLE void retrySequence(const QString &pictureId);

signals:
    void enabledChanged();
    void showOnMapChanged();
    void statusChanged();
    void featuresChanged();
    void filtersChanged();
    void cacheChanged();
    void sequenceChanged();
    void contributorLookupChanged();

private:
    struct TileKey
    {
        int zoom;
        int x;
        int y;

        QString path() const;
        bool operator==(const TileKey &other) const;
    };

    QList<TileKey> visibleTiles(const QGeoRectangle &bounds, int zoom) const;
    QUrl tileUrl(const TileKey &tile) const;
    QString preferenceKey() const;
    void restorePreference();
    void schedule();
    void loadViewport();
    void requestNext();
    void collectFeatures();
    bool acceptsPicture(const StreetImagery::Picture &picture) const;
    void stopRequest();
    void setStatus(bool loading, const QString &error = {});
    void requestSequencePage(const QUrl &url, int page, quint64 generation);
    void startSequence(const QString &pictureId, bool force);

    QSettings &m_settings;
    ApplicationProfiles *m_profiles;
    const Provider m_provider;
    const QString m_accessToken;
    const QUrl m_tileEndpoint;
    QUrl m_photoEndpoint;
    QUrl m_sequenceEndpoint;
    QUrl m_contributorEndpoint = QUrl(QStringLiteral("https://api.panoramax.xyz/api/users/search"));
    QNetworkAccessManager m_network;
    QCache<QString, StreetImagery::Tile> m_cache;
    QTimer m_settle;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_sequenceReply;
    QPointer<QNetworkReply> m_contributorReply;
    QList<StreetImagery::Picture> m_sequencePictures;
    QSet<QString> m_sequencePictureIds;
    QHash<QString, QUrl> m_sequencePhotos;
    QSet<QUrl> m_sequencePages;
    QString m_sequenceId;
    QString m_sequenceError;
    bool m_sequenceLoading = false;
    quint64 m_sequenceGeneration = 0;
    QByteArray m_response;
    QList<TileKey> m_tiles;
    QList<TileKey> m_pending;
    QGeoRectangle m_bounds;
    StreetImagery::Tile m_features;
    Mapillary::Filters m_filters;
    QString m_contributor;
    QString m_contributorLabel;
    QString m_contributorLookupError;
    QString m_contributorLookupId;
    QString m_contributorLookupLabel;
    QString m_error;
    int m_zoom = 0;
    bool m_enabled = false;
    bool m_showOnMap = false;
    bool m_loading = false;
};
