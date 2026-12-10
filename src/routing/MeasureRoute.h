#pragma once

#include "RouteProvider.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

namespace OsmAnd { class GpxDocument; }
class MapView;
class ApplicationProfiles;
class PluginPackages;

class MeasureRoute : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("map/MapView.h")
    Q_MOC_INCLUDE("settings/ApplicationProfiles.h")
    Q_MOC_INCLUDE("plugins/PluginPackages.h")
    Q_PROPERTY(QVariantList points READ points NOTIFY changed)
    Q_PROPERTY(QVariantList paths READ paths NOTIFY changed)
    Q_PROPERTY(MapView *mapView READ mapView WRITE setMapView)
    Q_PROPERTY(QString routingProfile READ routingProfile NOTIFY changed)
    Q_PROPERTY(QVariantList routingProfiles READ routingProfiles NOTIFY routingProfilesChanged FINAL)
    Q_PROPERTY(ApplicationProfiles *applicationProfiles READ applicationProfiles WRITE setApplicationProfiles NOTIFY routingProfilesChanged FINAL)
    Q_PROPERTY(PluginPackages *pluginPackages READ pluginPackages WRITE setPluginPackages NOTIFY routingProfilesChanged FINAL)
    Q_PROPERTY(bool calculating READ calculating NOTIFY changed)
    Q_PROPERTY(bool canRecalculate READ canRecalculate NOTIFY changed)
    Q_PROPERTY(double routingProgress READ routingProgress NOTIFY changed)
    Q_PROPERTY(QString routingError READ routingError NOTIFY changed)
    Q_PROPERTY(QString recalculationError READ recalculationError NOTIFY changed)
    Q_PROPERTY(double distanceMeters READ distanceMeters NOTIFY changed)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY changed)
    Q_PROPERTY(bool startingSegment READ startingSegment NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool modified READ modified NOTIFY changed)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY changed)
    Q_PROPERTY(bool approximating READ approximating NOTIFY changed)
    Q_PROPERTY(bool approximationPreview READ approximationPreview NOTIFY changed)
    Q_PROPERTY(QString approximationError READ approximationError NOTIFY changed)
    Q_PROPERTY(double approximationProgress READ approximationProgress NOTIFY changed)
    Q_PROPERTY(bool approximationWarningNeeded READ approximationWarningNeeded NOTIFY changed)
    Q_PROPERTY(bool pointRoutingRestricted READ pointRoutingRestricted NOTIFY changed)

public:
    using ApproximationFunction = std::function<RouteProvider::Route(
        const QList<QUrl> &, const QList<QPointF> &, const QString &, double,
        const RouteProvider::Options &, const std::shared_ptr<RouteProvider::ApproximationProgress> &)>;
    explicit MeasureRoute(QObject *parent = nullptr);
    MeasureRoute(ApproximationFunction approximation, QObject *parent);
    ~MeasureRoute() override;

    enum ProfileScope { NewPoints, EntireRoute, BeforePoint, AfterPoint, IncomingLeg, OutgoingLeg };
    Q_ENUM(ProfileScope)

    enum PointOperation { TrimBefore, TrimAfter, SplitBefore, SplitAfter, JoinSegments, NewSegment };
    Q_ENUM(PointOperation)

    QVariantList points() const;
    QVariantList paths() const;
    MapView *mapView() const;
    void setMapView(MapView *map);
    void setRoutingMaps(const QList<QUrl> &maps);
    QString routingProfile() const { return m_state.profile; }
    QVariantList routingProfiles() const;
    ApplicationProfiles *applicationProfiles() const;
    void setApplicationProfiles(ApplicationProfiles *profiles);
    PluginPackages *pluginPackages() const;
    void setPluginPackages(PluginPackages *plugins);
    bool calculating() const { return m_calculating || m_recalculating; }
    double routingProgress() const;
    QString routingError() const { return m_routingError; }
    QString recalculationError() const { return m_recalculationError; }
    bool hasRoutedLegs() const;
    bool canRecalculate() const;
    bool load(const OsmAnd::GpxDocument &document, int segment = -1, int route = -1,
              const QString &sourceName = {});
    QString sourceName() const { return m_sourceName; }
    std::shared_ptr<OsmAnd::GpxDocument> toGpx() const;
    double distanceMeters() const;
    int selectedIndex() const { return m_state.selected; }
    bool startingSegment() const { return m_state.startingSegment; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool modified() const { return m_state.serial != m_savedSerial; }
    Q_INVOKABLE void markSaved();
    bool approximating() const { return m_approximating; }
    bool approximationPreview() const { return !m_preview.isEmpty(); }
    QString approximationError() const { return m_approximationError; }
    double approximationProgress() const;
    bool approximationWarningNeeded() const;
    bool pointRoutingRestricted() const;
    void setSelectedIndex(int index);

    Q_INVOKABLE bool append(const QPointF &point);
    Q_INVOKABLE bool addMapPoint(const QPointF &point, int index, const QString &mode);
    Q_INVOKABLE bool addBefore(int index, const QPointF &point);
    Q_INVOKABLE bool addAfter(int index, const QPointF &point);
    Q_INVOKABLE bool movePoint(int index, const QPointF &point);
    Q_INVOKABLE bool canReorderPoint(int from, int to) const;
    Q_INVOKABLE bool reorderPoint(int from, int to);
    Q_INVOKABLE bool removePoint(int index);
    Q_INVOKABLE bool canEditPoint(int index, PointOperation operation) const;
    Q_INVOKABLE bool editPoint(int index, PointOperation operation);
    Q_INVOKABLE bool hasLegAt(int index, bool incoming) const;
    Q_INVOKABLE bool reverse();
    Q_INVOKABLE bool setRoutingProfile(const QString &profile, ProfileScope scope);
    Q_INVOKABLE bool clear();
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();
    Q_INVOKABLE void cancelRouting();
    Q_INVOKABLE void retryRouting();
    Q_INVOKABLE bool recalculateAll();
    Q_INVOKABLE void reset();
    Q_INVOKABLE bool previewApproximation(const QString &profile, double distance);
    Q_INVOKABLE void cancelApproximation();
    Q_INVOKABLE bool applyApproximation();
    Q_INVOKABLE bool connectTrackStraight();

signals:
    void changed();
    void routingProfilesChanged();

private:
    struct SourcePoint;
    struct SourceDocument;
    struct SavedSegment;

    struct Point {
        QPointF location;
        bool startsSegment = false;
        std::shared_ptr<const SourcePoint> source;
        QString profile;
    };

    struct State {
        QList<Point> points;
        int selected = -1;
        QString profile;
        bool startingSegment = false;
        // A gap travels with its preceding point, even when it is last.
        bool trailingGap = false;
        QList<RouteProvider::Route> matchedSegments;
        QList<std::shared_ptr<const SavedSegment>> savedSegments;
        bool skipApproximationWarning = false;
        quint64 serial = 0;
    };

    struct Leg {
        QPointF start;
        QPointF end;
        QString profile;

        bool operator==(const Leg &other) const
        {
            return start.x() == other.start.x() && start.y() == other.start.y()
                && end.x() == other.end.x() && end.y() == other.end.y() && profile == other.profile;
        }

        friend size_t qHash(const Leg &leg, size_t seed)
        {
            return qHashMulti(seed, leg.start.x(), leg.start.y(), leg.end.x(), leg.end.y(), leg.profile);
        }
    };

    struct Calculation {
        int revision;
        Leg leg;
        RouteProvider::Route route;
    };

    bool contains(int index) const;
    bool startsSegment(int index) const;
    int adjacentBoundary(int index) const;
    bool insert(int index, const QPointF &point, bool afterSelectedPoint = false);
    void commit(State next);
    Leg legAt(qsizetype index) const;
    const RouteProvider::Route *matchedSegment(qsizetype index, bool includePreview) const;
    QList<QList<QPointF>> geometry() const;
    void invalidateRoutes();
    void invalidateApproximation();
    void scheduleRoutes();
    void cancelRecalculation();

    State m_state;
    quint64 m_nextSerial = 0;
    quint64 m_savedSerial = 0;
    std::shared_ptr<const SourceDocument> m_source;
    QString m_sourceName;
    QList<State> m_undo;
    QList<State> m_redo;
    QPointer<MapView> m_map;
    QPointer<ApplicationProfiles> m_profiles;
    QPointer<PluginPackages> m_plugins;
    QString resolveProfile(const QString &profile) const;
    void profileSourcesChanged();
    QList<QUrl> m_maps;
    QHash<Leg, RouteProvider::Route> m_routes;
    struct Recalculation {
        int revision = 0;
        quint64 routerGeneration = 0;
        QHash<Leg, RouteProvider::Route> routes;
        QList<qsizetype> rebuiltSegments;
        QString error;
    };
    QFutureWatcher<Recalculation> m_recalculationWorker;
    std::shared_ptr<RouteProvider::ApproximationProgress> m_recalculationControl;
    int m_recalculationRevision = 0;
    bool m_recalculating = false;
    QString m_recalculationError;
    QFutureWatcher<Calculation> m_worker;
    std::shared_ptr<RouteProvider::ApproximationProgress> m_routingControl;
    bool m_routingCancelled = false;
    double m_routingProgress = 0;
    double m_routingProgressScale = 0;
    QTimer m_routingTimer;
    struct ApproximationResult {
        int revision = 0;
        QList<RouteProvider::Route> segments;
        QString error;
    };
    QFutureWatcher<ApproximationResult> m_approximationWorker;
    ApproximationFunction m_approximation;
    QTimer m_approximationTimer;
    std::shared_ptr<RouteProvider::ApproximationProgress> m_approximationProgress;
    QList<RouteProvider::Route> m_preview;
    QString m_previewProfile;
    quint64 m_previewRouterGeneration = 0;
    QString m_approximationError;
    bool m_approximating = false;
    int m_approximationRevision = 0;
    int m_revision = 0;
    bool m_workerRunning = false;
    bool m_calculating = false;
    QString m_routingError;
};
