#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QGeoCoordinate>
#include <QJsonObject>
#include <QMap>
#include <QPointF>
#include <QPointer>
#include <QStringList>
#include <QtQmlIntegration>
#include <memory>

class MarkerHistoryTransaction;
class Favorites;
class Tracks;

class MapMarkers : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QStringList favoriteGroups READ favoriteGroups NOTIFY favoriteGroupsChanged FINAL)
    Q_PROPERTY(QStringList waypointTracks READ waypointTracks NOTIFY waypointTracksChanged FINAL)
    Q_PROPERTY(bool hasActive READ hasActive NOTIFY hasActiveChanged FINAL)
    Q_PROPERTY(bool canUndoMoveToHistory READ canUndoMoveToHistory NOTIFY historyMoveChanged FINAL)
    Q_PROPERTY(QGeoCoordinate firstActiveLocation READ firstActiveLocation NOTIFY firstActiveLocationChanged FINAL)
    Q_PROPERTY(QVariantList sideMarkers READ sideMarkers NOTIFY sideMarkersChanged FINAL)

public:
    enum Order { ByName, FarthestFirst, NearestFirst, NewestFirst, OldestFirst };
    Q_ENUM(Order)

    struct Marker {
        QString name;
        QPointF location;
        int color = 0;
        bool passed = false;
        bool fromFavorite = false;
        QString favoriteGroup;
        QString trackFile;
        int waypoint = -1;
        qint64 createdAt = 0;
        qint64 visitedAt = 0;
        QString favoriteId;
        QString id;
        QString poiOrigin;
        bool operator==(const Marker &other) const;
    };

    explicit MapMarkers(const QString &path, Favorites *favorites = nullptr, Tracks *tracks = nullptr,
                        QObject *parent = nullptr);

    ~MapMarkers() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const;
    QStringList favoriteGroups() const;
    QStringList waypointTracks() const;
    QList<Marker> activeMarkers() const;
    bool hasActive() const;
    bool canUndoMoveToHistory() const;
    QGeoCoordinate firstActiveLocation() const;
    QVariantList sideMarkers() const;
    Q_INVOKABLE QString sideMarkerDistance(int index, const QPointF &origin, int unit) const;
    Q_INVOKABLE QString sideMarkerEta(int index, const QPointF &origin, double speed, qint64 now) const;
    static QColor color(int index);

    Q_INVOKABLE bool add(const QString &name, const QPointF &location);
    Q_INVOKABLE bool addPoi(const QString &name, const QPointF &location, const QString &origin);
    Q_INVOKABLE bool setPassed(int row, bool passed);
    Q_INVOKABLE int markerState(const QString &id) const;
    Q_INVOKABLE bool setPassedById(const QString &id, bool passed);
    Q_INVOKABLE bool moveActiveToHistory();
    Q_INVOKABLE bool undoMoveToHistory();
    Q_INVOKABLE bool moveToTop(int row);
    Q_INVOKABLE bool sortActive(Order order, const QPointF &reference);
    Q_INVOKABLE int saveAsTrack(const QString &name);
    Q_INVOKABLE bool remove(int row);
    Q_INVOKABLE bool clearStandaloneHistory();
    Q_INVOKABLE bool setFavoriteGroupEnabled(const QString &group, bool enabled);
    Q_INVOKABLE QStringList waypointCategories(const QString &fileName) const;
    Q_INVOKABLE QStringList selectedWaypointCategories(const QString &fileName) const;
    Q_INVOKABLE bool setWaypointCategories(QString fileName, const QStringList &categories);
    Q_INVOKABLE QVariantList activeRouteChoices() const;
    QList<QPointF> selectedActiveLocations(const QList<int> &rows) const;
    void reloadAfterGpxMove();
    void beginLocalOperationsRefresh();

signals:
    void errorChanged();
    void favoriteGroupsChanged();
    void waypointTracksChanged();
    void hasActiveChanged();
    void historyMoveChanged();
    void firstActiveLocationChanged();
    void sideMarkersChanged();

private:
    bool addMarker(const QString &name, const QPointF &location, const QString &poiOrigin);
    void restoreMarkers();
    friend class MarkerHistoryTransaction;
    enum Role { Name = Qt::UserRole + 1, Location, Color, Passed, FromFavorite, FavoriteGroup, TrackFile, TrackGroup, CreatedAt, Id };
    using TrackGroups = QMap<QString, QStringList>;

    bool save(QList<Marker> markers);
    bool save(QList<Marker> markers, QStringList groups, TrackGroups trackGroups,
              const QString *selectionFile = nullptr, quint64 *selectionRevision = nullptr);
    void apply(QList<Marker> markers);
    QList<Marker> synchronizedMarkers(const QStringList &groups, const TrackGroups &trackGroups,
                                      const QMap<QString, QString> &relocated = {},
                                      const QMap<QString, QString> &renamedGroups = {}) const;
    bool fail(const QString &message);

    QString m_path;
    QJsonObject m_archivedTracks;
    QString m_error;
    QPointer<Favorites> m_favorites;
    QPointer<Tracks> m_tracks;
    QStringList m_favoriteGroups;
    TrackGroups m_trackGroups;
    QMap<QString, quint64> m_waypointRevisions;
    quint64 m_commitRevision = 0;
    QList<Marker> m_markers;
    QList<Marker> m_lastHistoryMove;
    int m_lastHistoryPosition = 0;
    bool m_refreshingLocalOperations = false;
    bool m_loadFailed = false;
    int m_favoriteGroupRevision = 0;
    quint64 m_errorRevision = 0;
    std::unique_ptr<MarkerHistoryTransaction> m_history;
};
