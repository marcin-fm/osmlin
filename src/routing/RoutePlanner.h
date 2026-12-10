#pragma once

#include "settings/ApplicationProfiles.h"
#include "NavigationZoom.h"
#include "RouteAnnouncements.h"
#include "RouteProgress.h"
#include "RouteProximity.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <optional>

class QSettings;
class Tracks;
struct NavigationLink;

class RoutePlanner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use MapView.routePlanner")
    Q_PROPERTY(ApplicationProfiles *applicationProfiles READ applicationProfiles WRITE setApplicationProfiles
               NOTIFY applicationProfilesChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString profile READ profile WRITE setProfile NOTIFY profileChanged FINAL)
    Q_PROPERTY(QString selectedApplicationProfile READ selectedApplicationProfile WRITE setSelectedApplicationProfile NOTIFY selectedApplicationProfileChanged FINAL)
    Q_PROPERTY(QVariantList routingApplicationProfiles READ applicationRoutingProfiles NOTIFY applicationProfilesChanged FINAL)
    Q_PROPERTY(QVariantList profiles READ profiles CONSTANT FINAL)
    Q_PROPERTY(bool usesOfflineRouter READ usesOfflineRouter NOTIFY profileChanged FINAL)
    Q_PROPERTY(bool fastProfile READ fastProfile NOTIFY profileChanged FINAL)
    Q_PROPERTY(bool supportsFastRouting READ supportsFastRouting NOTIFY profileChanged FINAL)
    Q_PROPERTY(CalculationMethod calculationMethod READ calculationMethod WRITE setCalculationMethod
               NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool considerTemporaryLimitations READ considerTemporaryLimitations WRITE setConsiderTemporaryLimitations
               NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool offRouteRecalculation READ offRouteRecalculation WRITE setOffRouteRecalculation NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool wrongDirectionRecalculation READ wrongDirectionRecalculation WRITE setWrongDirectionRecalculation NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(double routeRecalculationDistance READ routeRecalculationDistance WRITE setRouteRecalculationDistance NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QVariantList routingOptions READ routingOptions NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString routingProvider READ routingProvider WRITE setRoutingProvider NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QStringList onlineRoutingInstances READ onlineRoutingInstances NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineRoutingInstance READ onlineRoutingInstance WRITE setOnlineRoutingInstance NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineRoutingInstanceName READ onlineRoutingInstanceName WRITE setOnlineRoutingInstanceName NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineRoutingUrl READ onlineRoutingUrl WRITE setOnlineRoutingUrl NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineRoutingVehicle READ onlineRoutingVehicle WRITE setOnlineRoutingVehicle NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineRoutingApiKey READ onlineRoutingApiKey WRITE setOnlineRoutingApiKey NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool onlineGpxApproximate READ onlineGpxApproximate WRITE setOnlineGpxApproximate NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QString onlineGpxApproximationProfile READ onlineGpxApproximationProfile WRITE setOnlineGpxApproximationProfile NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool onlineGpxTimestamps READ onlineGpxTimestamps WRITE setOnlineGpxTimestamps NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(bool onlineGpxFallback READ onlineGpxFallback WRITE setOnlineGpxFallback NOTIFY routingOptionsChanged FINAL)
    Q_PROPERTY(QVariantList routeAlternatives READ routeAlternatives NOTIFY routeChanged FINAL)
    Q_PROPERTY(int routeAlternativeIndex READ routeAlternativeIndex WRITE setRouteAlternativeIndex NOTIFY routeChanged FINAL)
    Q_PROPERTY(QVariantList avoidedRoads READ avoidedRoads NOTIFY avoidedRoadsChanged FINAL)
    Q_PROPERTY(bool canAvoidRoad READ canAvoidRoad NOTIFY canAvoidRoadChanged FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY routeChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY routeChanged FINAL)
    Q_PROPERTY(QString routeWarning READ routeWarning NOTIFY routeChanged FINAL)
    Q_PROPERTY(QVariantList steps READ steps NOTIFY routeChanged FINAL)
    Q_PROPERTY(QVariantMap elevationChart READ elevationChart NOTIFY routeChanged FINAL)
    Q_PROPERTY(bool publicTransport READ publicTransport NOTIFY profileChanged FINAL)
    Q_PROPERTY(QVariantList transitChoices READ transitChoices NOTIFY routeChanged FINAL)
    Q_PROPERTY(QVariantList transitLegs READ transitLegs NOTIFY routeChanged FINAL)
    Q_PROPERTY(int transitIndex READ transitIndex WRITE setTransitIndex NOTIFY routeChanged FINAL)
    Q_PROPERTY(bool guiding READ guiding NOTIFY guidanceChanged FINAL)
    Q_PROPERTY(bool guidancePaused READ guidancePaused NOTIFY guidanceChanged FINAL)
    Q_PROPERTY(bool arrivalPending READ arrivalPending NOTIFY arrivalPendingChanged FINAL)
    Q_PROPERTY(QString arrivalError READ arrivalError NOTIFY arrivalPendingChanged FINAL)
    Q_PROPERTY(bool resumePending READ resumePending NOTIFY resumePendingChanged FINAL)
    Q_PROPERTY(QString resumeProblem READ resumeProblem NOTIFY resumePendingChanged FINAL)
    Q_PROPERTY(QString guidance READ guidance NOTIFY guidanceChanged FINAL)
    Q_PROPERTY(QVariantMap navigation READ navigation NOTIFY navigationChanged FINAL)
    Q_PROPERTY(bool showArrivalTime READ showArrivalTime WRITE setShowArrivalTime NOTIFY showArrivalTimeChanged FINAL)
    Q_PROPERTY(bool showIntermediateArrivalTime READ showIntermediateArrivalTime WRITE setShowIntermediateArrivalTime NOTIFY showIntermediateArrivalTimeChanged FINAL)
    Q_PROPERTY(ArrivalDistance arrivalDistance READ arrivalDistance WRITE setArrivalDistance NOTIFY arrivalDistanceChanged FINAL)
    Q_PROPERTY(bool snapToRoad READ snapToRoad WRITE setSnapToRoad NOTIFY snapToRoadChanged FINAL)
    Q_PROPERTY(bool alwaysShowSpeedLimit READ alwaysShowSpeedLimit WRITE setAlwaysShowSpeedLimit NOTIFY alwaysShowSpeedLimitChanged FINAL)
    Q_PROPERTY(AutoZoomScale autoZoomScale READ autoZoomScale WRITE setAutoZoomScale NOTIFY autoZoomScaleChanged FINAL)
    Q_PROPERTY(int autoFollowDelay READ autoFollowDelay WRITE setAutoFollowDelay NOTIFY autoFollowDelayChanged FINAL)
    Q_PROPERTY(QString autoFollowProfile READ autoFollowProfile WRITE setAutoFollowProfile NOTIFY autoFollowDelayChanged FINAL)
    Q_PROPERTY(bool voiceMuted READ voiceMuted WRITE setVoiceMuted NOTIFY voiceMutedChanged FINAL)
    Q_PROPERTY(QString voiceProvider READ voiceProvider WRITE setVoiceProvider NOTIFY voiceProviderChanged FINAL)
    Q_PROPERTY(QVariantList voiceProviders READ voiceProviders NOTIFY voiceProvidersChanged FINAL)
    Q_PROPERTY(bool speakStreetNames READ speakStreetNames WRITE setSpeakStreetNames NOTIFY speakStreetNamesChanged FINAL)
    Q_PROPERTY(bool speakExitNumbers READ speakExitNumbers WRITE setSpeakExitNumbers NOTIFY speakExitNumbersChanged FINAL)
    Q_PROPERTY(bool turnByTurnDirections READ turnByTurnDirections WRITE setTurnByTurnDirections NOTIFY turnByTurnDirectionsChanged FINAL)
    Q_PROPERTY(int keepInforming READ keepInforming WRITE setKeepInforming NOTIFY keepInformingChanged FINAL)
    Q_PROPERTY(bool speakGpsStatus READ speakGpsStatus WRITE setSpeakGpsStatus NOTIFY speakGpsStatusChanged FINAL)
    Q_PROPERTY(int spokenWarnings READ spokenWarnings NOTIFY spokenWarningsChanged FINAL)
    Q_PROPERTY(double speedLimitTolerance READ speedLimitTolerance WRITE setSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
    Q_PROPERTY(double minimumSpeedLimitTolerance READ minimumSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
    Q_PROPERTY(double maximumSpeedLimitTolerance READ maximumSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
    Q_PROPERTY(QList<QPointF> stops READ stops NOTIFY stopsChanged FINAL)
    Q_PROPERTY(bool hasDestination READ hasDestination NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate routeStart READ routeStart NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate routeDestination READ accessibilityDestination NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QList<QPointF> draftStops READ draftStops NOTIFY draftStopsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate draftStart READ draftStart NOTIFY draftEndpointsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate draftDestination READ draftDestination NOTIFY draftEndpointsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate nextTarget READ nextTarget NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate bearingTarget READ bearingTarget NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(bool followingTrack READ followingTrack NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackFromBeginning READ trackFromBeginning WRITE setTrackFromBeginning NOTIFY trackFromBeginningChanged FINAL)
    Q_PROPERTY(bool trackRouteConnections READ trackRouteConnections WRITE setTrackRouteConnections
               NOTIFY trackRouteConnectionsChanged FINAL)
    Q_PROPERTY(bool trackUsesRoutePoints READ trackUsesRoutePoints NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackConnectRoutePointsStraight READ trackConnectRoutePointsStraight
               WRITE setTrackConnectRoutePointsStraight NOTIFY trackConnectRoutePointsStraightChanged FINAL)
    Q_PROPERTY(bool trackReverse READ trackReverse NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackRecalculateReverse READ trackRecalculateReverse WRITE setTrackRecalculateReverse
               NOTIFY trackReverseStrategyChanged FINAL)
    Q_PROPERTY(bool trackHasSavedRoute READ trackHasSavedRoute NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool canSaveTrack READ canSaveTrack NOTIFY routeChanged FINAL)

public:
    enum State { Idle, PickStart, PickDestination, Calculating, Ready, Failed };
    Q_ENUM(State)
    enum AutoZoomScale { ZoomOff, ZoomClose, ZoomFar, ZoomFarthest };
    Q_ENUM(AutoZoomScale)
    enum ArrivalDistance { ArrivalEarly, ArrivalNormal, ArrivalLate, ArrivalVeryLate };
    Q_ENUM(ArrivalDistance)
    enum SpokenWarning {
        TrafficWarnings = 1, Cameras = 2, Pedestrians = 4, Tunnels = 8, SpeedLimit = 16,
        RouteRecalculation = 32, RouteDeviation = 64
    };
    Q_ENUM(SpokenWarning)
    enum CalculationMethod {
        Automatic = int(RouteProvider::CalculationMethod::Automatic),
        StandardOnly = int(RouteProvider::CalculationMethod::StandardOnly),
        FastOnly = int(RouteProvider::CalculationMethod::FastOnly)
    };
    Q_ENUM(CalculationMethod)

    explicit RoutePlanner(QObject *parent = nullptr);
    ~RoutePlanner() override;

    ApplicationProfiles *applicationProfiles() const;
    void setApplicationProfiles(ApplicationProfiles *profiles);
    UnitFormatter::SpeedUnit speedUnit() const;
    State state() const;
    QString profile() const;
    void setProfile(const QString &profile);
    QString selectedApplicationProfile() const { return m_selectedApplicationProfile; }
    void setSelectedApplicationProfile(const QString &id);
    QVariantList profiles() const { return RouteProvider::profiles(); }
    Q_INVOKABLE QVariantList applicationRoutingProfiles() const;
    bool usesOfflineRouter() const { return RouteProvider::usesOfflineRouter(m_profile); }
    bool fastProfile() const { return RouteProvider::profileSpeed(m_profile) > 10; }
    bool supportsFastRouting() const { return RouteProvider::supportsFastRouting(m_profile); }
    CalculationMethod calculationMethod() const;
    void setCalculationMethod(CalculationMethod method);
    bool considerTemporaryLimitations() const;
    void setConsiderTemporaryLimitations(bool enabled);
    bool offRouteRecalculation() const;
    void setOffRouteRecalculation(bool enabled);
    bool wrongDirectionRecalculation() const;
    void setWrongDirectionRecalculation(bool enabled);
    double routeRecalculationDistance() const;
    void setRouteRecalculationDistance(double distance);
    QVariantList routingOptions() const;
    QString routingProvider() const;
    QStringList onlineRoutingInstances() const;
    QString onlineRoutingInstance() const;
    void setOnlineRoutingInstance(const QString &id);
    QString onlineRoutingInstanceName() const;
    void setOnlineRoutingInstanceName(const QString &name);
    Q_INVOKABLE QString onlineRoutingNameForInstance(const QString &id) const;
    Q_INVOKABLE void addOnlineRoutingInstance();
    Q_INVOKABLE void removeOnlineRoutingInstance();
    void setRoutingProvider(const QString &provider);
    QString onlineRoutingUrl() const;
    void setOnlineRoutingUrl(const QString &url);
    QString onlineRoutingVehicle() const;
    void setOnlineRoutingVehicle(const QString &vehicle);
    QString onlineRoutingApiKey() const;
    void setOnlineRoutingApiKey(const QString &key);
    bool onlineGpxApproximate() const;
    void setOnlineGpxApproximate(bool value);
    QString onlineGpxApproximationProfile() const;
    void setOnlineGpxApproximationProfile(const QString &value);
    bool onlineGpxTimestamps() const;
    void setOnlineGpxTimestamps(bool value);
    bool onlineGpxFallback() const;
    void setOnlineGpxFallback(bool value);
    QVariantList routeAlternatives() const;
    int routeAlternativeIndex() const { return m_routeAlternativeIndex; }
    void setRouteAlternativeIndex(int index);
    QVariantList avoidedRoads() const;
    bool canAvoidRoad() const;
    QString summary() const;
    QString routeWarning() const;
    QString error() const;
    QVariantList steps() const;
    QVariantMap elevationChart() const;
    bool publicTransport() const;
    QVariantList transitChoices() const;
    QVariantList transitLegs() const;
    int transitIndex() const;
    void setTransitIndex(int index);
    const RouteProvider::TransitItinerary *transitItinerary() const;
    const QList<QPointF> &points() const;
    const QList<RouteProvider::Alarm> &alarms() const;
    QSet<qsizetype> duplicateAlarmIndexes() const;
    qsizetype routeEdge() const { return m_routeEdge; }
    qsizetype measuredRouteNode() const { return m_latestMeasuredProgress.currentNode; }
    double distanceToRoutePoint(qsizetype point) const;
    double pointAnnouncementRadius(double speed, int seconds) const;
    QList<double> simulationSpeeds() const;
    QList<qsizetype> simulationTrafficLights() const;
    bool guiding() const;
    bool guidancePaused() const { return m_guidancePaused; }
    bool arrivalPending() const { return m_arrivalPending; }
    QString arrivalError() const { return m_arrivalError; }
    bool resumePending() const { return m_resumePending; }
    QString resumeProblem() const { return m_resumeProblem; }
    QString guidance() const;
    QVariantMap navigation() const;
    bool showArrivalTime() const;
    void setShowArrivalTime(bool show);
    bool showIntermediateArrivalTime() const;
    void setShowIntermediateArrivalTime(bool show);
    ArrivalDistance arrivalDistance() const;
    void setArrivalDistance(ArrivalDistance choice);
    double arrivalRadius() const;
    bool snapToRoad() const;
    void setSnapToRoad(bool enabled);
    QGeoPositionInfo displayPosition(const QGeoPositionInfo &fix, bool *snapped = nullptr) const;
    bool alwaysShowSpeedLimit() const;
    void setAlwaysShowSpeedLimit(bool always);
    AutoZoomScale autoZoomScale() const;
    void setAutoZoomScale(AutoZoomScale scale);
    int autoFollowDelay() const;
    void setAutoFollowDelay(int seconds);
    QString autoFollowProfile() const;
    void setAutoFollowProfile(const QString &profile);
    int manualZoomPauseMs() const;
    std::optional<NavigationZoom::Maneuver> autoZoomManeuver() const;
    bool voiceMuted() const;
    void setVoiceMuted(bool muted);
    QString voiceProvider() const;
    void setVoiceProvider(const QString &provider);
    QVariantList voiceProviders() const;
    void setAvailableVoiceEngines(const QStringList &engines);
    bool speakStreetNames() const;
    void setSpeakStreetNames(bool enabled);
    bool speakExitNumbers() const;
    void setSpeakExitNumbers(bool enabled);
    bool turnByTurnDirections() const;
    void setTurnByTurnDirections(bool enabled);
    int keepInforming() const;
    void setKeepInforming(int minutes);
    bool speakGpsStatus() const;
    void setSpeakGpsStatus(bool enabled);
    int spokenWarnings() const;
    Q_INVOKABLE void setSpokenWarning(SpokenWarning warning, bool enabled);
    double speedLimitTolerance() const;
    double minimumSpeedLimitTolerance() const;
    double maximumSpeedLimitTolerance() const;
    void setSpeedLimitTolerance(double value);
    void setSettings(QSettings &settings);
    QJsonArray avoidedRoadsForBackup() const;
    bool restoreAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error);
    QList<QPointF> stops() const;
    QList<QPointF> navigationTargets() const;
    bool hasDestination() const { return m_destinationSet || (followingTrack() && !m_route.points.isEmpty()); }
    QGeoCoordinate routeStart() const;
    QList<QPointF> draftStops() const { return m_draftStops; }
    QGeoCoordinate draftStart() const;
    QGeoCoordinate draftDestination() const;
    QGeoCoordinate nextTarget() const;
    QGeoCoordinate bearingTarget() const;
    QGeoCoordinate accessibilityDestination() const;
    QGeoCoordinate accessibilityDirectionTarget() const;
    const RouteProgress::Update *progressForFix(const QGeoPositionInfo &fix) const;
    bool followingTrack() const;
    QList<RouteProximity::Place> trackWaypoints() const;
    bool trackFromBeginning() const { return m_trackFromBeginning; }
    void setTrackFromBeginning(bool enabled);
    bool trackRouteConnections() const { return m_trackRouteConnections; }
    bool trackUsesRoutePoints() const;
    bool trackConnectRoutePointsStraight() const { return m_track.connectRoutePointsStraight; }
    void setTrackConnectRoutePointsStraight(bool enabled);
    bool trackReverse() const { return m_track.reverse; }
    bool trackRecalculateReverse() const { return m_trackRecalculateReverse; }
    void setTrackRecalculateReverse(bool enabled);
    bool trackHasSavedRoute() const;
    void setTrackRouteConnections(bool enabled);
    bool canSaveTrack() const;

    void setMaps(const QList<QUrl> &maps);
    void restoreNavigation(Tracks *tracks, const QGeoPositionInfo &fix);
    Q_INVOKABLE void resumeSavedNavigation();
    Q_INVOKABLE void discardSavedNavigation();
    RouteProvider::Options optionsForProfile(const QString &profile) const;
    void choosePoint(const QPointF &point);
    void updatePosition(const QGeoPositionInfo &fix, bool estimated = false);
    static bool isRoutingFixAccurate(const QGeoPositionInfo &fix);
    void resetGpsObservation();
    void endTunnelEstimate() { m_tunnelEstimated = false; }
    bool tunnelEstimateActive() const { return m_tunnelEstimated; }
    bool hasNewerGpsObservation() const {
        return m_gpsObservedTime.isValid() && m_gpsScheduledTime.isValid()
            && m_gpsObservedTime > m_gpsScheduledTime;
    }
    void setSimulatedNavigation(bool simulated);
    QGeoPositionInfo estimateTunnelPosition(qint64 elapsedMs) const;
    void beginLinkedRoute(const NavigationLink &link, const QGeoPositionInfo &fix);
    bool followTrack(Tracks *tracks, int row, int segment, int route, const QGeoPositionInfo &fix);
    bool followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix);

    Q_INVOKABLE void begin();
    Q_INVOKABLE void repeatDirection();
    Q_INVOKABLE void setRoutingSwitch(const QString &id, bool enabled);
    Q_INVOKABLE void setRoutingChoice(const QString &group, const QString &id);
    Q_INVOKABLE void setRoutingDimension(const QString &id, double value);
    Q_INVOKABLE void avoidRoad(const QPointF &point, double routeSearchRadius);
    Q_INVOKABLE void removeAvoidedRoad(int index);
    Q_INVOKABLE void beginFrom(const QPointF &point);
    Q_INVOKABLE void beginTo(const QPointF &point, const QGeoPositionInfo &fix, const QString &name = {}, bool address = false);
    bool beginThrough(const QList<QPointF> &points);
    Q_INVOKABLE void changeDestination();
    Q_INVOKABLE bool quickActionPoint(const QPointF &point, int action);
    Q_INVOKABLE bool quickActionRemoveNext();
    Q_INVOKABLE void toggleQuickActionAutoZoom();
    Q_INVOKABLE void addStop(const QPointF &point);
    // Positions: 0 = first intermediate, 1 = last intermediate, 2 = new destination.
    Q_INVOKABLE bool insertStop(const QPointF &point, int position, const QString &name = {}, bool address = false);
    Q_INVOKABLE bool replaceDraftEndpoint(const QPointF &point, bool start, const QString &name = {}, bool address = false);
    Q_INVOKABLE void moveStop(int from, int to);
    Q_INVOKABLE void beginStopEdit();
    Q_INVOKABLE void cancelStopEdit();
    Q_INVOKABLE bool applyStopEdit();
    void sortStopsByDistance(const QGeoCoordinate &currentLocation = {});
    Q_INVOKABLE void removeStop(int index);
    Q_INVOKABLE bool moveRouteTarget(int index, int direction);
    Q_INVOKABLE bool removeRouteTarget(int index, const QPointF &expected);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void reverse();
    Q_INVOKABLE void startGuidance();
    Q_INVOKABLE void pauseGuidance();
    Q_INVOKABLE void stopGuidance();
    Q_INVOKABLE void finishArrival();
    Q_INVOKABLE void continueAfterArrival();
    Q_INVOKABLE void recalculateAfterArrival();
    Q_INVOKABLE bool saveTrack(Tracks *tracks, const QString &name, bool shown);
    Q_INVOKABLE bool exportDirections(const QUrl &file) const;
    std::function<QString(const QString &)> maneuverRenderer() const { return m_maneuverRenderer; }

signals:
    void navigationTargetSelected(const QPointF &point, const QString &name = {}, bool address = false);
    void gpsLocationLost();
    void intermediateArrived();
    void applicationProfilesChanged();
    void unitsChanged();
    void stateChanged();
    void profileChanged();
    void selectedApplicationProfileChanged();
    void routingOptionsChanged();
    void avoidedRoadsChanged();
    void canAvoidRoadChanged();
    void roadAvoidanceFailed(const QString &message);
    void routeChanged();
    void routeCalculationSucceeded();
    void rerouteFailed(const QString &message);
    void routeEdgeChanged();
    void measuredRouteProgress(const QGeoPositionInfo &fix);
    void guidanceChanged();
    void arrivalPendingChanged();
    void resumePendingChanged();
    void guidanceStarted();
    void guidanceResumed();
    void guidanceRouteChanged();
    void navigationChanged();
    void showArrivalTimeChanged();
    void showIntermediateArrivalTimeChanged();
    void arrivalDistanceChanged();
    void snapToRoadChanged();
    void alwaysShowSpeedLimitChanged();
    void autoZoomScaleChanged();
    void autoFollowDelayChanged();
    void voiceMutedChanged();
    void voiceProviderChanged();
    void voiceProvidersChanged();
    void speakStreetNamesChanged();
    void speakExitNumbersChanged();
    void turnByTurnDirectionsChanged();
    void keepInformingChanged();
    void speakGpsStatusChanged();
    void spokenWarningsChanged();
    void speedLimitToleranceChanged();
    void speak(const QString &text);
    void playPointCue();
    void speakCommands(const QString &text, const QVariantList &commands);
    void stopSpeaking();
    void stopsChanged();
    void draftStopsChanged();
    void draftEndpointsChanged();
    void nextTargetChanged();
    void trackChanged();
    void trackSelectionChanged();
    void trackConnectRoutePointsStraightChanged();
    void trackFromBeginningChanged();
    void trackRouteConnectionsChanged();
    void trackReverseStrategyChanged();

private:
    void reconcileApplicationRoutingProfile(const QString &preferred = {});
    std::function<QString(const QString &)> m_maneuverRenderer;
    struct AvoidedRoadsPlan {
        QMap<QString, QList<RouteProvider::Road>> additions;
        QMap<QString, QVariant> originals;
        QMap<QString, QVariantList> updates;
        QSet<QString> absent;
    };
    bool planAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error,
                          AvoidedRoadsPlan &plan) const;
    bool canEditRouteTargets() const;
    friend class MapViewTest;
    QString formatDistance(double distance) const;
    QString guidanceText(const RouteProgress::Update &progress) const;
    void refreshUnits();
    void calculate();
    void startCalculation(const QPointF &start);
    void finishReroute(RouteProvider::Route route);
    void setState(State state);
    void announce(const RouteProgress::Update &progress, const QGeoPositionInfo &fix, bool repeat = false);
    void announceWarnings(const RouteProgress::Update &progress, const QGeoPositionInfo &fix);
    void announceRoute(bool recalculated);
    void announceCommand(const QString &text, const QString &name, const QVariantList &args = {});
    void announceDeviation(const RouteProgress::Update &progress, qint64 timestamp);
    void resetRouteWarnings();
    void updateNavigation(const RouteProgress::Update &progress, const QGeoPositionInfo &fix);
    void setRouteEdge(qsizetype edge);
    const QList<RouteProvider::Parameter> &availableParameters() const;
    void applyLinkedRoutingParameters(const NavigationLink &link);
    void routingOptionChanged(const QString &category, const QString &id, const QVariant &override);
    void addAvoidedRoad(const RouteProvider::Road &road);
    void saveAvoidedRoads();
    void saveNavigation();
    void initializeGuidance(bool paused, bool restarting = true);
    void clearNavigation();
    void setArrivalPending(bool pending);

    bool m_arrivalPending = false;
    QString m_arrivalError;
    struct ArrivalRecalculationSnapshot {
        RouteProvider::Route route;
        QList<RouteProvider::Route> alternatives;
        QPointF start;
        QGeoPositionInfo trackStart;
        QList<QPointF> stops;
    };
    std::optional<ArrivalRecalculationSnapshot> m_arrivalBeforeRecalculation;

    QList<QUrl> m_maps;
    QPointF m_start;
    QPointF m_end;
    QList<QPointF> m_stops;
    QList<QPointF> m_draftStops;
    QList<QPair<QPointF, QString>> m_draftStopNames;
    QList<QPointF> m_draftAddressStops;
    QList<QPointF> m_stopEditOriginal;
    QPointF m_stopEditStart;
    QPointF m_stopEditEnd;
    std::optional<QPointF> m_draftStart;
    QPointF m_draftEnd;
    QString m_draftEndName;
    bool m_draftEndAddress = false;
    QString m_stopEditProfile;
    bool m_stopEditDestinationSet = false;
    bool m_stopEditHasStart = false;
    bool m_editingStops = false;
    qsizetype m_passedStops = 0;
    qsizetype m_rerouteStopOffset = 0;
    bool m_destinationSet = false;
    bool m_waitingForLinkedRouteFix = false;
    qsizetype m_requestedStopOffset = 0;
    State m_state = Idle;
    QString m_profile = QStringLiteral("car");
    QString m_selectedApplicationProfile;
    RouteProvider::Route m_route;
    QList<RouteProvider::Route> m_routeChoices;
    int m_routeAlternativeIndex = 0;
    int m_transitIndex = 0;
    RouteProvider::TrackSelection m_track;
    QString m_trackFile;
    bool m_resumePending = false;
    bool m_resumeRequested = false;
    bool m_resumeBlocked = false;
    QString m_resumeProblem;
    Tracks *m_resumeTracks = nullptr;
    QGeoPositionInfo m_resumeFix;
    bool m_resuming = false;
    bool m_restorePaused = false;
    QGeoPositionInfo m_trackStart;
    double m_trackRemaining = -1;
    bool m_trackFromBeginning = false;
    bool m_trackRouteConnections = true;
    bool m_trackRecalculateReverse = true;
    RouteProgress m_progress;
    RouteAnnouncements m_announcements;
    qint64 m_deviationAnnouncedAt = 0;
    qint64 m_deviationRepeatAfter = 0;
    bool m_turnAroundAnnounced = false;
    qsizetype m_nextAlarm = 0;
    QSet<qsizetype> m_seenAlarms;
    QHash<RouteProvider::AlarmType, QPair<qsizetype, qint64>> m_recentAlarms;
    QSettings *m_settings = nullptr;
    mutable QHash<QString, QList<RouteProvider::Parameter>> m_availableParameters;
    QHash<QString, RouteProvider::Options> m_routingOptions;
    QHash<QString, bool> m_offRouteRecalculation;
    QHash<QString, bool> m_wrongDirectionRecalculation;
    QHash<QString, double> m_routeRecalculationDistance;
    QHash<QString, bool> m_voiceMuted;
    QHash<QString, QString> m_voiceProviders;
    QStringList m_voiceEngines;
    QHash<QString, bool> m_speakStreetNames;
    QHash<QString, bool> m_speakExitNumbers;
    QHash<QString, bool> m_turnByTurnDirections;
    QHash<QString, int> m_keepInforming;
    QHash<QString, bool> m_speakGpsStatus;
    QTimer m_gpsLostTimer;
    bool m_gpsLost = false;
    bool m_simulatedNavigation = false;
    bool m_tunnelEstimated = false;
    QDateTime m_gpsObservedTime;
    QDateTime m_gpsScheduledTime;
    std::optional<qint64> m_lastSpokenAt;
    QHash<QString, int> m_spokenWarnings;
    QHash<QString, double> m_speedLimitTolerances;
    QHash<QString, bool> m_showArrivalTime;
    QHash<QString, bool> m_showIntermediateArrivalTime;
    QHash<QString, ArrivalDistance> m_arrivalDistances;
    QHash<QString, bool> m_snapToRoad;
    QHash<QString, bool> m_alwaysShowSpeedLimit;
    QHash<QString, AutoZoomScale> m_autoZoomScales;
    QHash<QString, AutoZoomScale> m_previousAutoZoomScales;
    bool m_quickActionRecalculation = false;
    QHash<QString, int> m_autoFollowDelays;
    QString m_autoFollowProfile;
    QVariantMap m_navigation;
    QString m_guidance;
    bool m_guiding = false;
    quint64 m_guidanceGeneration = 0;
    quint64 m_calculationGeneration = 0;
    bool m_guidancePaused = false;
    bool m_rerouting = false;
    QGeoPositionInfo m_latestFix;
    QGeoPositionInfo m_progressFix;
    RouteProgress::Update m_latestProgress;
    RouteProgress::Update m_latestMeasuredProgress;
    qsizetype m_routeEdge = -1;
    QPointer<ApplicationProfiles> m_applicationProfiles;
    QElapsedTimer m_rerouteFinished;
    int m_rerouteWait = 0;
    QFutureWatcher<RouteProvider::Route> m_worker;
    QFutureWatcher<std::optional<RouteProvider::Road>> m_roadLookup;
    bool m_roadLookupPending = false;
    bool m_completingRoadLookup = false;
    bool m_discardRoadLookup = false;
    bool m_changingAvoidedRoads = false;
    bool m_calculationInFlight = false;
    bool m_discardCalculation = false;
    bool m_recalculate = false;
};
