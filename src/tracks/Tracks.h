#pragma once
#include <atomic>

#include "tracks/filter/SmartTrackFolders.h"
#include "route-info/RouteInfoRange.h"

#include <QAbstractListModel>
#include <QGeoRectangle>
#include <QHash>
#include <QMap>
#include <QPointF>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <QtQmlIntegration>

#include <functional>
#include <memory>
#include <optional>

class QSettings;
class TrackDisplayCoordinator;
class NearestTrackCities;
class GpxTrackLoader;
class TrackFolderLifecycle;
class TrackWaypointWorkflow;
class TrackGpsFilterTransaction;

namespace OsmAnd { class GpxDocument; class IObfsCollection; }

class Tracks : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(SortMode sortMode READ sortMode NOTIFY sortModeChanged FINAL)
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged FINAL)
    Q_PROPERTY(SmartTrackFolders *smartFolders READ smartFolders CONSTANT FINAL)
    Q_PROPERTY(QStringList shownFiles READ shownFiles NOTIFY visibilityChanged FINAL)
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum SortMode {
        Nearest, NearestToMapCenter, LastModified, NameAscending, NameDescending,
        DateAscending, DateDescending, DistanceDescending, DistanceAscending,
        DurationDescending, DurationAscending, ValueDescending, ValueAscending
    };
    Q_ENUM(SortMode)

    enum class SortScope { Tracks, OrganizedByName, OrganizedByValue };
    Q_ENUM(SortScope)

    struct Segment {
        QList<QPointF> points;
        quint32 color;
        QString width;
        QList<double> speeds;
        QList<quint32> colors;
        QList<double> elevations;
        QMap<QString, QList<double>> sensorValues;
        QList<quint32> wallColors;
        bool showArrows = false;
        bool start = false;
        bool finish = false;
        QString visualization;
        QString lineStyle;
        QString linePosition;
        QString wallColor;
        double exaggeration = 1;
        double fixedHeight = 1000;
        QList<int> originalIndices;
        QList<int> originalFirstIndices;
        QList<RouteInfoRange> routeInfo;
        QString routeInfoAttribute;
    };

    struct Waypoint {
        int index;
        QString name;
        QString category;
        QPointF location;
        bool passed;
        qint64 createdAt;
        qint64 visitedAt;
    };

    struct WaypointPin {
        QPointF location;
        QString fileName;
        QVariantMap waypoint;
    };

    explicit Tracks(const QString &directory, QObject *parent = nullptr);
    ~Tracks() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    int count() const { return rowCount(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const;
    QList<Segment> visibleSegments() const;
    QList<WaypointPin> visibleWaypointPins() const;
    QGeoRectangle bounds(int row) const;
    std::shared_ptr<const OsmAnd::GpxDocument> document(int row) const;
    std::shared_ptr<const OsmAnd::GpxDocument> documentForFile(const QString &fileName) const;
    Q_INVOKABLE int rowForFile(const QString &fileName) const;
    Q_INVOKABLE int existingRowForFile(const QString &fileName) const;
    QGeoCoordinate historyStartForFile(const QString &fileName) const;
    Q_INVOKABLE QString fileName(int row) const;
    Q_INVOKABLE QString entryIdentity(int row) const;
    Q_INVOKABLE int rowForIdentity(const QString &identity) const;
    Q_INVOKABLE QString renameTrackForIdentity(const QString &identity, const QString &name);
    Q_INVOKABLE void restoreErrorIfUnchanged(const QString &expected, const QString &previous);
    Q_INVOKABLE bool removeTrackForIdentity(const QString &identity);
    QList<Waypoint> waypoints(int row) const;
    bool isShown(int row) const;
    QStringList shownFiles() const;
    void setMapCollection(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    bool setWaypointVisitedAt(int row, int waypoint, qint64 visitedAt);
    Q_INVOKABLE bool addWaypoint(const QString &fileName, const QPointF &location,
                                 const QString &name, const QString &category, const QString &description,
                                 const QVariantMap &appearance = {});
    Q_INVOKABLE bool updateWaypoint(const QString &fileName, const QVariantMap &original,
                                    const QString &name, const QString &category, const QString &description,
                                    const QVariantMap &appearance = {});
    Q_INVOKABLE bool removeWaypoint(const QString &fileName, const QVariantMap &original);
    Q_INVOKABLE QVariantList waypointGroups(int row) const;
    Q_INVOKABLE bool setWaypointGroupVisible(const QString &fileName, const QString &group, bool visible);
    Q_INVOKABLE bool updateWaypointGroup(const QString &fileName, const QString &group,
                                         const QVariantMap &changes);
    Q_INVOKABLE bool removeSegment(const QString &fileName, const QVariantMap &choice);
    bool saveRecording(const OsmAnd::GpxDocument &document, const QString &fileName,
                       const QList<QPair<QString, QString>> &rawLinks = {});
    bool saveRoute(const OsmAnd::GpxDocument &document, const QString &name, bool shown);
    int saveWaypoints(OsmAnd::GpxDocument &document, const QString &name);
    int saveGeneratedTrack(OsmAnd::GpxDocument &document, const QString &name);
    static bool canImportGpx(const QString &path);
    void refreshDownloadedTrack(const QUrl &file);
    static bool isValidWidth(const QString &width);

    SortMode sortMode() const { return m_sortMode; }
    Q_INVOKABLE bool setSortMode(SortMode mode);
    Q_INVOKABLE SortMode folderSortMode(const QString &folder) const;
    Q_INVOKABLE bool setFolderSortMode(const QString &folder, SortMode mode);
    Q_INVOKABLE bool setSubfolderSortMode(const QString &folder, SortMode mode);
    QStringList folders() const;
    SmartTrackFolders *smartFolders() { return &m_smartFolders; }
    Q_INVOKABLE int countInFolder(const QString &folder) const;
    Q_INVOKABLE QStringList filesInFolders(const QStringList &folders) const;
    Q_INVOKABLE bool createFolder(const QString &parent, const QString &name);
    Q_INVOKABLE bool renameFolder(const QString &folder, const QString &name);
    Q_INVOKABLE bool moveFolder(const QString &folder, const QString &destination);
    Q_INVOKABLE bool removeFolder(const QString &folder);
    enum MoveConflict { RefuseConflict, DuplicateTrack, ReplaceTrack };
    Q_ENUM(MoveConflict)
    Q_INVOKABLE bool hasMoveConflict(const QString &fileName, const QString &destination) const;
    Q_INVOKABLE bool moveTrack(const QString &fileName, const QString &destination,
                               MoveConflict conflict = RefuseConflict);
    Q_INVOKABLE QString suggestedRouteName() const;
    Q_INVOKABLE QString name(int row) const;
    Q_INVOKABLE QVariantMap overview(int row) const;
    Q_INVOKABLE QVariantList activityOptions() const;
    Q_INVOKABLE QString activity(int row) const;
    Q_INVOKABLE bool setActivity(const QString &fileName, const QString &activity);
    Q_INVOKABLE QVariantMap chart(int row) const;
    Q_INVOKABLE QVariantMap segmentChart(int row, const QVariantMap &choice) const;
    Q_INVOKABLE QVariantMap segmentIntervals(int row, const QVariantMap &choice,
                                              const QString &type, double interval) const;
    Q_INVOKABLE QVariantMap gpsFilterLimits(const QString &fileName) const;
    Q_INVOKABLE QVariantMap gpsFilterSettings(const QString &fileName) const;
    Q_INVOKABLE bool setGpsFilterSettings(const QString &fileName, const QVariantMap &options);
    Q_INVOKABLE QVariantMap previewGpsFilter(const QString &fileName, const QVariantMap &options) const;
    Q_INVOKABLE QString filteredTrackNameError(const QString &fileName, const QString &name) const;
    Q_INVOKABLE QString filteredTrackNameError(const QString &fileName, const QString &name,
                                               const QString &destination) const;
    Q_INVOKABLE bool saveFilteredTrack(const QString &fileName, const QString &name, const QVariantMap &options);
    Q_INVOKABLE bool saveFilteredTrack(const QString &fileName, const QString &name,
                                       const QVariantMap &options, const QString &destination);
    Q_INVOKABLE QVariantMap splitOptions(int row) const;
    Q_INVOKABLE QVariantMap intervals(int row) const;
    Q_INVOKABLE bool setSplitOptions(int row, const QString &type, double interval);
    Q_INVOKABLE bool setJoinSegments(int row, bool joined);
    Q_INVOKABLE QVariantMap appearance(int row) const;
    Q_INVOKABLE QVariantList gradientPalettes(const QString &coloring) const;
    Q_INVOKABLE bool setAppearance(int row, const QString &color, const QString &width);
    Q_INVOKABLE bool setGradientAppearance(int row, const QString &color, const QString &width, const QString &coloring);
    Q_INVOKABLE bool setBatchAppearance(const QStringList &files, const QVariantMap &changes);
    Q_INVOKABLE bool setAppearanceForIdentity(const QString &identity, const QVariantMap &changes);
    Q_INVOKABLE bool importGpx(const QUrl &file, const QString &destination = {});
    bool importGpxWithSourceTime(const QUrl &file, const QString &destination, qint64 sourceTime, bool &timeSaved,
                                 QString *importedFile = nullptr);
    Q_INVOKABLE bool exportGpx(const QString &fileName, const QUrl &destination);
    Q_INVOKABLE bool exportGpxForIdentity(const QString &identity, const QUrl &destination);
    bool exportBackupGpx(const QString &fileName, const QUrl &destination);
    Q_INVOKABLE QString renameTrack(int row, const QString &name);
    Q_INVOKABLE bool removeTrack(int row);
    Q_INVOKABLE bool removeTrackFile(const QString &fileName);
    Q_INVOKABLE bool setShown(int row, bool shown);
    Q_INVOKABLE bool showFiles(const QStringList &files);
    Q_INVOKABLE bool setShownFiles(const QStringList &files);
    Q_INVOKABLE bool toggleAllShown();

signals:
    void countChanged();
    void errorChanged();
    void sortModeChanged();
    void foldersChanged();
    void visibilityChanged();
    void waypointsChanged();
    void tracksRelocated(const QMap<QString, QString> &paths);
    void trackRemoved(const QString &fileName);
    void backupSettingsChanged();

private:
    class QuickActionVisibility
    {
    public:
        explicit QuickActionVisibility(Tracks &tracks) : m_tracks(tracks) {}

        bool toggle();
        void relocate(const QMap<QString, QString> &paths);
        void remove(const QString &file);

    private:
        QString selectionPath() const;

        Tracks &m_tracks;
    };
    friend class GpxTrackLoader;
    friend class TrackFolderLifecycle;
    friend class FilteredTrackCopy;
    friend class TrackSegmentEditor;
    friend class TrackRoutePublication;
    friend class TrackRecordingPublication;
    friend class TrackLibraryPublication;
    friend class TrackWaypointWorkflow;
    friend class TrackGpsFilterTransaction;
    friend class TrackList;
    friend class PlaceBackup;
    friend class CloudGpxImport;
    friend class LocalBackupImport;
    friend class MapViewTest;
    friend class TrackFilterReentryTest;
    enum Role { Name = Qt::UserRole + 1, Shown, Start, FileName, Modified, Created, Distance, Duration };

    struct Track {
        QUuid identity = QUuid::createUuid();
        QString file;
        QString name;
        QString activity;
        QSet<QString> hiddenWaypointGroups;
        QList<Segment> segments;
        QList<Waypoint> waypoints;
        QGeoRectangle bounds;
        QPointF start;
        QGeoCoordinate analysisStart;
        QGeoCoordinate historyAnalysisStart;
        qint64 modified = 0;
        qint64 created = 0;
        qint64 fileSize = 0;
        QVariantMap overview;
        QVariantMap appearance;
        QVariantMap importedAppearance;
        QVariantMap importedSplit;
        QVariantMap splitOverride;
        QVariantMap gpsFilter;
        bool canJoinSegments = false;
        bool joinSegments = false;
        bool shown = true;

        void replaceContent(Track loaded);
    };

    static bool hasContent(const Track &track);
    static std::optional<SortMode> decodeSortMode(const QByteArray &key, SortScope scope);
    struct SavedSelection;
    void loadLibrary();
    void loadSortSettings(const QSettings &selection);
    void writeFolderSortSettings(QSettings &selection) const;
    static bool isSortModeAllowed(SortMode mode, SortScope scope);
    static SortMode defaultSortMode(const QString &folder, SortScope scope);
    SortMode smartSortMode(const QString &folder, SortScope scope, const QString &organization,
                           const QString &group) const;
    bool setSmartSortMode(const QString &folder, SortScope scope, const QString &organization,
                          const QString &group, SortMode mode);
    QString folderPath(const QString &folder) const;
    QString managedFilePath(const QString &fileName) const;
    bool exportGpx(const QString &fileName, const QUrl &destination, bool basicAppearanceInMetadata);
    bool relocateTrack(int row, const QString &fileName, bool replace = false);
    bool ensureFolder(const QString &folder, QStringList &created);
    bool removeEmptyFolder(const QString &folder);
    void removeEntry(int row);
    void removeLibraryRow(int row);
    void reloadAfterEdit(int row, const QString &path);
    void addTrack(Track track);
    void setError(const QString &error);
    bool setShownFilesWithCommit(const QStringList &files, const std::function<void()> &committed,
                                 QString *deferredError = nullptr);
    QStringList absentBackupTracks() const;
    static void retainBackupPaths(const QSettings &selection, const QString &key,
                                  const QStringList &absent, QStringList &paths);
    void saveSettings(int excludedRow = -1, QString *deferredError = nullptr);
    void requestNearestCities();
    void resolveNearestCities();
    void refreshFilteredDisplay();
    void refreshSlopeDisplay();

    Q_SIGNAL void nearestCitiesChanged();

    QString m_directory;
    struct VisibilityOperations {
        quint64 successfulHides = 0;
    };
    std::shared_ptr<VisibilityOperations> m_visibilityOperations = std::make_shared<VisibilityOperations>();
    SmartTrackFolders m_smartFolders;
    QList<Track> m_tracks;
    // Invalidate on path changes and row shifts before notifying observers.
    mutable std::optional<QHash<QString, int>> m_rowsByFile;
    QString m_error;
    std::shared_ptr<bool> m_displayNotificationPending = std::make_shared<bool>(false);
    SortMode m_sortMode = LastModified;
    std::unique_ptr<TrackFolderLifecycle> m_folderLifecycle;
    std::unique_ptr<QuickActionVisibility> m_quickActionVisibility;
    std::unique_ptr<TrackWaypointWorkflow> m_waypointWorkflow;
    std::unique_ptr<TrackGpsFilterTransaction> m_gpsFilterTransaction;
    std::unique_ptr<NearestTrackCities> m_nearestCities;
    std::unique_ptr<TrackDisplayCoordinator> m_display;
    std::function<void()> m_filteredCopyPublishTestHook;
};
