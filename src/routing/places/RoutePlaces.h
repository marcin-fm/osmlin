#pragma once

#include "routing/RouteProximity.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQmlIntegration>
#include <memory>

class ApplicationProfiles;
class Favorites;
class MapSearch;
class QGeoPositionInfo;
class QSettings;
class RoutePlanner;
namespace OsmAnd { class SimpleQueryController; }

class RoutePlaces : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool showFavorites READ showFavorites WRITE setShowFavorites NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool showWaypoints READ showWaypoints WRITE setShowWaypoints NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool announceWaypoints READ announceWaypoints WRITE setAnnounceWaypoints NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool announceFavorites READ announceFavorites WRITE setAnnounceFavorites NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool announcePoi READ announcePoi WRITE setAnnouncePoi NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool showAlarms READ showAlarms WRITE setShowAlarms NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int visibleAlarmTypes READ visibleAlarmTypes NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int radius READ radius WRITE setRadius NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QString poiFilter READ poiFilter WRITE setPoiFilter NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int poiRadius READ poiRadius WRITE setPoiRadius NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QVariantList poiFilters READ poiFilters NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool poiBusy READ poiBusy NOTIFY poiBusyChanged FINAL)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged FINAL)

public:
    enum VisibleAlarm { Traffic = 1, Cameras = 2, Pedestrians = 4, Tunnels = 8 };
    Q_ENUM(VisibleAlarm)
    RoutePlaces(QSettings &settings, ApplicationProfiles &profiles, Favorites &favorites);
    ~RoutePlaces() override;

    void setPlanner(RoutePlanner *planner);
    void setSearch(MapSearch *search);
    bool showFavorites() const;
    void setShowFavorites(bool show);
    bool showWaypoints() const;
    void setShowWaypoints(bool show);
    bool announceWaypoints() const;
    void setAnnounceWaypoints(bool enabled);
    bool announceFavorites() const;
    void setAnnounceFavorites(bool enabled);
    bool announcePoi() const;
    void setAnnouncePoi(bool enabled);
    bool showAlarms() const;
    void setShowAlarms(bool show);
    int visibleAlarmTypes() const;
    Q_INVOKABLE bool setVisibleAlarmType(VisibleAlarm type, bool visible);
    int radius() const;
    void setRadius(int metres);
    QString poiFilter() const;
    void setPoiFilter(const QString &filter);
    int poiRadius() const;
    void setPoiRadius(int metres);
    QVariantList poiFilters() const;
    bool poiBusy() const;
    QVariantList places() const;
    Q_INVOKABLE void dismiss(int index);

signals:
    void optionsChanged();
    void placesChanged();
    void poiBusyChanged();

private:
    friend class MapViewTest;
    friend class RoutePoiSearchLifetimeTest;
    enum Kind { Favorite, Poi, Alarm, Waypoint };
    QString profileKey() const;
    void rebuild();
    void rebuildWaypoints();
    void rebuildFavorites();
    void resetForRoute();
    void publish();
    void queuePoiSearch();
    void startPoiSearch();
    void setPoiBusy(bool busy);
    void announcePoints(const QGeoPositionInfo &fix);
    bool waypointDismissed(qsizetype index) const;

    struct DismissedPlace {
        RouteProximity::Place place;
        Kind kind;
        qsizetype alarmIndex;
        qsizetype poiIndex = -1;
        qsizetype waypointOccurrence = -1;
    };

    QSettings &m_settings;
    ApplicationProfiles &m_profiles;
    Favorites &m_favorites;
    int m_radius = 500;
    int m_poiRadius = 100;
    QPointer<RoutePlanner> m_planner;
    QPointer<MapSearch> m_search;
    QList<RouteProximity::Match> m_matches;
    QList<RouteProximity::Match> m_waypointMatches;
    QList<RouteProximity::Match> m_poiMatches;
    QList<DismissedPlace> m_dismissed;
    QList<QPointF> m_route;
    QList<qint64> m_routeMetres;
    qsizetype m_publishedNode = 0;
    QHash<QString, int> m_announcementStates;
    QVariantList m_places;
    QFutureWatcher<QList<RouteProximity::Match>> m_poiWorker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_poiController;
    bool m_poiBusy = false;
};
