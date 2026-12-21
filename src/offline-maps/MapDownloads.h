#pragma once

#include "LiveUpdateSchedule.h"
#include "LiveMapInventory.h"
#include "local-operations/LocalMapOperations.h"
#include "MapCatalog.h"
#include "MapRegionBrowser.h"
#include "RegionBoundaryDownload.h"
#include "transfer/MapTransfer.h"

#include <QAbstractListModel>
#include <QDir>
#include <QPoint>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQmlIntegration>
#include <functional>

namespace LocalMapOrder {

enum class Sort { Name, LargestFirst, NameDescending };
enum class Group {
    Unknown = -1,
    Standard,
    Roads,
    Terrain,
    Nautical,
    Travel,
    Stars,
    Fonts,
    Online,
    Tracks,
    Weather,
    Voices
};

inline Group groupFor(MapCatalog::Type type)
{
    switch (type) {
    case MapCatalog::Type::Standard: return Group::Standard;
    case MapCatalog::Type::Roads: return Group::Roads;
    case MapCatalog::Type::Contours:
    case MapCatalog::Type::Hillshade:
    case MapCatalog::Type::Slope:
    case MapCatalog::Type::GeoTiff: return Group::Terrain;
    case MapCatalog::Type::Depth:
    case MapCatalog::Type::DepthContour: return Group::Nautical;
    case MapCatalog::Type::Wikipedia:
    case MapCatalog::Type::Travel: return Group::Travel;
    case MapCatalog::Type::StarMap: return Group::Stars;
    case MapCatalog::Type::Font: return Group::Fonts;
    case MapCatalog::Type::Sqlite: return Group::Online;
    case MapCatalog::Type::Gpx: return Group::Tracks;
    case MapCatalog::Type::Weather: return Group::Weather;
    case MapCatalog::Type::Voice: return Group::Voices;
    }
    return Group::Unknown;
}

inline bool precedes(bool leftBackedUp, MapCatalog::Type leftType, qint64 leftSize, const QString &leftTitle,
                     bool rightBackedUp, MapCatalog::Type rightType, qint64 rightSize, const QString &rightTitle,
                     Sort sort)
{
    if (leftBackedUp != rightBackedUp)
        return !leftBackedUp;

    auto leftGroup = groupFor(leftType);
    auto rightGroup = groupFor(rightType);
    if (leftGroup == Group::Unknown)
        leftGroup = Group::Stars;
    if (rightGroup == Group::Unknown)
        rightGroup = Group::Stars;
    if (leftGroup != rightGroup)
        return leftGroup < rightGroup;

    if (sort == Sort::LargestFirst && leftSize != rightSize)
        return leftSize > rightSize;
    const auto comparison = leftTitle.compare(rightTitle, Qt::CaseInsensitive);
    return sort == Sort::NameDescending ? comparison > 0 : comparison < 0;
}

}

class QSettings;

class MapDownloads : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString activity READ activity NOTIFY stateChanged FINAL)
    Q_PROPERTY(qreal progress READ progress NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY stateChanged FINAL)
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged FINAL)
    Q_PROPERTY(LocalSort localSort READ localSort WRITE setLocalSort NOTIFY localSortChanged FINAL)
    Q_PROPERTY(int catalogType READ catalogType WRITE setCatalogType NOTIFY catalogTypeChanged FINAL)
    Q_PROPERTY(QStringList catalogTypes READ catalogTypes CONSTANT FINAL)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY updateCountChanged FINAL)
    Q_PROPERTY(int drawerUpdateCount READ drawerUpdateCount NOTIFY drawerUpdateCountChanged FINAL)
    Q_PROPERTY(bool automaticLiveUpdates READ automaticLiveUpdates WRITE setAutomaticLiveUpdates NOTIFY automaticLiveUpdatesChanged FINAL)
    Q_PROPERTY(QString regionTitle READ regionTitle NOTIFY regionChanged FINAL)
    Q_PROPERTY(QString regionDescription READ regionDescription NOTIFY regionChanged FINAL)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY regionChanged FINAL)
    Q_PROPERTY(bool regionBoundariesAvailable READ regionBoundariesAvailable NOTIFY regionBoundariesChanged FINAL)
    Q_PROPERTY(bool regionDownloadActive READ regionDownloadActive NOTIFY regionDownloadChanged FINAL)
    Q_PROPERTY(QString regionDownloadError READ regionDownloadError NOTIFY regionDownloadChanged FINAL)
    Q_PROPERTY(QStringList browsePath READ browsePath NOTIFY regionChanged FINAL)
    Q_PROPERTY(QString recoverableDownload READ recoverableDownload NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString regionBoundariesPath READ regionBoundariesPath CONSTANT FINAL)

public:
    enum View { AllMaps, LocalMaps, Updates };
    Q_ENUM(View)
    enum LocalSort { Name, LargestFirst, NameDescending };
    Q_ENUM(LocalSort)
    enum LocalOperation { Backup, Restore, Delete };
    Q_ENUM(LocalOperation)

    using Region = MapRegionBrowser::Region;

    struct DownloadedRegion {
        enum State { Installed, UpdateAvailable, BackedUp };
        State state;
        QList<QList<QPoint>> boundaries;
    };

    struct PluginCatalog {
        QList<Region> regions;
        QList<MapCatalog::Entry> entries;
    };

    explicit MapDownloads(QString directory,
                          QUrl catalog = QUrl(QStringLiteral("https://download.osmand.net/get_indexes?gzip")),
                          QUrl endpoint = QUrl(QStringLiteral("https://download.osmand.net/download")),
                          QUrl liveIndex = QUrl(QStringLiteral("https://osmand.net/check_live")),
                          QString packagedRegions = {});
    ~MapDownloads() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filter() const;
    void setFilter(const QString &filter);
    QString error() const;
    QString activity() const;
    qreal progress() const;
    bool canCancel() const;
    View view() const;
    void setView(View view);
    LocalSort localSort() const { return m_localSort; }
    void setLocalSort(LocalSort sort);
    int catalogType() const;
    void setCatalogType(int type);
    QStringList catalogTypes() const;
    int updateCount() const;
    int drawerUpdateCount() const;
    bool automaticLiveUpdates() const;
    void setAutomaticLiveUpdates(bool enabled);
    QString regionTitle() const;
    QString regionDescription() const;
    bool canGoBack() const;
    bool regionBoundariesAvailable() const { return m_regionBoundariesAvailable; }
    bool regionDownloadActive() const { return m_regionDownload.active(); }
    QString regionDownloadError() const { return m_regionDownload.error(); }
    void setRegionDownloadUrl(const QUrl &url) { m_regionDownloadUrl = url; }
    Q_INVOKABLE void downloadRegionBoundaries();
    Q_INVOKABLE void cancelRegionBoundaryDownload() { m_regionDownload.cancel(); }
    QString regionBoundariesPath() const { return m_regionBoundariesPath; }
    void setRegions(const QList<Region> &regions);
    void setPluginCatalog(const QString &owner, PluginCatalog catalog);
    Q_INVOKABLE void enterRegion(const QString &id);
    Q_INVOKABLE void backRegion();
    void setSettings(QSettings &settings);
    void runDueLiveUpdatesOnce();
    bool dueLiveUpdatesFailed() const { return m_liveOneShotFailed || m_liveSchedulePending; }
    // Returns available bytes at the install directory, or -1 when unavailable.
    void setAvailableSpaceProvider(std::function<qint64(const QString &)> provider);
    void setWifiConnectionProvider(std::function<bool()> provider);
    void setMeteredConnectionProvider(std::function<bool()> provider);
    void setLocalOperationGuard(std::function<QString(const QUrl &)> guard);
    using StagedValidator = std::function<QString(const QString &)>;
    void setWeatherReplacementHooks(std::function<StagedValidator(const QUrl &)> begin,
                                    std::function<void(bool)> finish);
    QStringList browsePath() const { return m_regionBrowser.path; }
    Q_INVOKABLE bool restoreBrowsePath(const QStringList &path);
    QString recoverableDownload() const;
    Q_INVOKABLE bool retryRecoverableDownload();
    Q_INVOKABLE void discardRecoverableDownload();
    Q_INVOKABLE QList<QUrl> installedMaps() const;
    Q_INVOKABLE bool isStandardMap(const QUrl &file) const;
    Q_INVOKABLE QVariantList installedRasterSources() const;
    Q_INVOKABLE QList<QUrl> installedElevationFiles() const;
    QList<DownloadedRegion> downloadedRegions() const;
    Q_INVOKABLE void selectWikipedia();
    Q_INVOKABLE void selectWikipediaAt(const QPointF &location, const QString &search);
    Q_INVOKABLE void selectStandardMapAt(const QPointF &location, const QString &search);
    Q_INVOKABLE bool selectNearbyStandardMaps(const QPointF &location);
    Q_INVOKABLE void browseStandardMaps();
    Q_INVOKABLE void openBrowser();
    Q_INVOKABLE QVariantMap neededTravelMaps(const QVariantList &articles) const;
    Q_INVOKABLE QVariantMap weatherRegionAt(const QPointF &location) const;
    Q_INVOKABLE QVariantMap itemDetails(const QString &archiveName) const;
    Q_INVOKABLE QVariantMap storageSummary() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void download(const QString &archiveName);
    Q_INVOKABLE void updateAll();
    Q_INVOKABLE void updateLive(const QString &baseMap);
    Q_INVOKABLE void confirmMeteredDownload(quint64 presentation, bool accepted);
    Q_INVOKABLE void confirmLowSpaceDownload(quint64 presentation, bool accepted);
    Q_INVOKABLE void confirmDuplicateMap(quint64 presentation, bool accepted);
    Q_INVOKABLE QVariantMap liveUpdatePreferences(const QString &baseMap) const;
    Q_INVOKABLE void setLiveUpdatePreferences(const QString &baseMap, int frequency, int timeOfDay, bool wifiOnly);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void changeLocalMap(const QString &name, bool backedUp, LocalOperation operation);
    Q_INVOKABLE QVariantMap changeLocalMaps(const QVariantList &items, LocalOperation operation);

signals:
    void filterChanged();
    void stateChanged();
    void viewChanged();
    void localSortChanged();
    void catalogTypeChanged();
    void updateCountChanged();
    void drawerUpdateCountChanged();
    void automaticLiveUpdatesChanged();
    void liveUpdateScheduleChanged();
    void regionChanged();
    void regionBoundariesChanged();
    void regionDownloadChanged();
    void downloadedRegionsChanged();
    void mapInstalled(const QUrl &file);
    void transferFinished(const QString &error);
    void mapRemoved(const QUrl &file);
    void gpxMetadataChanged();
    void localOperationsRefreshing();
    void dueLiveUpdatesFinished();
    void meteredDownloadConfirmationRequested(quint64 presentation);
    void lowSpaceDownloadConfirmationRequested(quint64 presentation);
    void duplicateMapConfirmationRequested(quint64 presentation);

private:
    std::function<QString(const QUrl &)> m_localOperationGuard;
    std::function<StagedValidator(const QUrl &)> m_beginWeatherReplacement;
    std::function<void(bool)> m_finishWeatherReplacement;
    QString m_regionBoundariesPath;
    QString m_packagedRegionsPath;
    bool m_explicitRegionBoundariesPath = false;
    bool m_regionBoundariesAvailable = false;
    RegionBoundaryDownload m_regionDownload;
    QUrl m_regionDownloadUrl{QStringLiteral("https://builder.osmand.net/basemap/regions.ocbf")};
    void loadRegionBoundaries();
    enum Role { Title = Qt::UserRole + 1, ArchiveName, LocalUrl, Size, UpdateAvailable, FileName, BackedUp, TypeLabel,
                 LiveAvailable, IsRegion, RegionId, SubName, LocalGroup, SourceName, LocalSize };
    using Row = MapRegionBrowser::Row;

    void updateRows();
    void setDrawerUpdateCount(int count);
    bool isStandardBrowse() const;
    bool supportsRegionBrowsing() const
    {
        using MapCatalog::Type;
        return m_catalogType != Type::StarMap && m_catalogType != Type::Font && m_catalogType != Type::Gpx;
    }
    void saveBrowsePath();
    void restoreSavedBrowsePath();
    const Region *currentRegion() const;
    void selectMapAt(const QPointF &location, const QString &search, MapCatalog::Type type);
    void checkInstalledMaps();
    void refreshLiveMaps();
    static QStringList localFiles(const QDir &directory);
    qint64 liveDataTimestamp(const QString &baseMap, const QString &region) const;
    LocalMapOperations localMapOperations();
    void publishLocalOperations(const QList<QUrl> &changedActiveMaps, LocalOperation operation, bool gpxChanged);
    QString liveSettingsKey(const QString &baseMap) const;
    LiveUpdateSchedule::Preferences livePreferences(const QString &key) const;
    LiveUpdateSchedule::Check readLiveSchedule(const QString &key) const;
    void writeLiveSchedule(const QString &key, const LiveUpdateSchedule::Check &schedule);
    void syncLiveSchedule();
    void checkDueLiveUpdates();
    bool deferMeteredDownload(std::function<void()> resume, quint64 catalogRevision = 0,
                              bool *promptIssued = nullptr);
    // True only when this call issues a confirmation or starts a transfer.
    bool downloadInternal(const QString &archiveName);
    bool rejectChangedManualCatalog(quint64 revision);
    bool rejectChangedBatch(quint64 revision, const QSet<QString> &updates);
    bool downloadConfirmationPending() const;
    quint64 nextConsentPresentation();
    bool hasDuplicateMap(const MapCatalog::Entry &entry) const;
    void fetchIndex(const QUrl &url, const QString &activity, const QString &region = {}, qint64 since = 0);
    bool startDownload(const MapCatalog::Entry &entry, bool keepBoth = false, quint64 catalogRevision = 0);
    void finishDownload(QString error = {});
    void finish(QString error = {}, bool transfer = false);
    QStringList recoverableDownloads() const;
    bool saveRecoverableDownloads(const QStringList &ids, const QVariantMap &owners);
    bool validateRecoveryOwner(const MapCatalog::Entry &entry);
    bool beginDownloadRecovery(const MapCatalog::Entry &entry);
    static void assignPluginCatalogOwner(const QString &owner, PluginCatalog &catalog);
    bool finishDownloadRecovery();
    QString localPath(const MapCatalog::Entry &entry) const;
    static QString installedSourceKey(const QString &fileName);
    void rememberInstalledSource(const MapCatalog::Entry &entry);
    void restoreInstalledSource(MapCatalog::Entry &entry) const;

    void rebuildCatalog();

    const QString m_directory;
    const QUrl m_catalog;
    const QUrl m_endpoint;
    const QUrl m_liveIndex;
    MapTransfer m_transfer;
    std::function<qint64(const QString &)> m_availableSpace;
    std::function<bool()> m_wifiConnected;
    std::function<bool()> m_meteredConnection;
    std::function<void()> m_pendingMeteredDownload;
    quint64 m_pendingMeteredPresentation = 0;
    quint64 m_nextConsentPresentation = 0;
    quint64 m_pendingMeteredRevision = 0;
    bool m_meteredDownloadConfirmed = false;
    QString m_pendingLowSpaceDownload;
    quint64 m_pendingLowSpacePresentation = 0;
    quint64 m_pendingLowSpaceRevision = 0;
    QString m_approvedLowSpaceDownload;
    bool m_pendingLowSpaceBatch = false;
    quint64 m_pendingBatchCatalogRevision = 0;
    QSet<QString> m_pendingBatchUpdates;
    quint64 m_catalogRevision = 1;
    bool m_approvedLowSpaceBatch = false;
    QString m_duplicatePendingId;
    quint64 m_duplicatePendingPresentation = 0;
    quint64 m_duplicatePendingRevision = 0;
    QString m_duplicateApprovedId;
    QTimer m_liveTimer;
    QSettings *m_settings = nullptr;
    QList<MapCatalog::Entry> m_entries;
    QList<MapCatalog::Entry> m_officialEntries;
    QList<Row> m_rows;
    MapRegionBrowser m_regionBrowser;
    QList<Region> m_officialRegions;
    QMap<QString, PluginCatalog> m_pluginCatalogs;
    QHash<QString, QList<QList<QPoint>>> m_regionBoundaries;
    bool m_catalogLoaded = false;
    bool m_catalogFromNetwork = false;
    int m_drawerUpdateCount = 0;
    LiveMapInventory m_liveMaps;
    QSet<QString> m_updates;
    MapCatalog::Entry m_installing;
    QString m_filter;
    QString m_error;
    QString m_activity;
    QString m_liveCheck;
    QStringList m_updateErrors;
    qreal m_progress = -1;
    bool m_liveScheduled = false;
    bool m_liveOneShot = false;
    bool m_liveOneShotFailed = false;
    bool m_liveSchedulePending = false;
    bool m_liveScheduleNotifyQueued = false;
    bool m_recoverableActive = false;
    QString m_activeRecoveryId;
    View m_view = AllMaps;
    LocalSort m_localSort = Name;
    MapCatalog::Type m_catalogType = MapCatalog::Type::Standard;
};
