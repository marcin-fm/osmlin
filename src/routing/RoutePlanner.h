#pragma once
#include "options/RoutingOptionStore.h"
#include "options/AvoidedRoads.h"
#include "options/RoutingProfileTransaction.h"
#include "NavigationZoom.h"
#include "presentation/NavigationPresentation.h"
#include "settings/UnitFormatter.h"
#include "gps/GpsObservation.h"
#include "routing/announcements/RouteAnnouncements.h"
#include "announcements/VoicePreferences.h"
#include "announcements/RouteAlarmGuidance.h"
#include "announcements/RouteDeviationAnnouncements.h"
#include "progress/RouteProgressSession.h"
#include "provider/TrackFollowingView.h"
#include "stop-edit/RoutePlanningSession.h"
#include "recovery/NavigationRecovery.h"
#include "calculation/CalculationLifecycle.h"
#include "calculation/RouteResult.h"
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariant>
#include <QtQmlIntegration>
#include <optional>
#include <memory>

class NavigationDisplayPreferences;
class RecalculationPreferences;
struct NavigationLink;

class RoutePlanner : public TrackFollowingView
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use MapView.routePlanner")
    Q_MOC_INCLUDE("settings/ApplicationProfiles.h")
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
    Q_PROPERTY(QList<QPointF> stops READ stops NOTIFY stopsChanged FINAL)
    Q_PROPERTY(bool hasDestination READ hasDestination NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate routeStart READ routeStart NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate routeDestination READ accessibilityDestination NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QList<QPointF> draftStops READ draftStops NOTIFY draftStopsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate draftStart READ draftStart NOTIFY draftEndpointsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate draftDestination READ draftDestination NOTIFY draftEndpointsChanged FINAL)
    Q_PROPERTY(QGeoCoordinate nextTarget READ nextTarget NOTIFY nextTargetChanged FINAL)
    Q_PROPERTY(QGeoCoordinate bearingTarget READ bearingTarget NOTIFY nextTargetChanged FINAL)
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
    void stopWorkers();

    ApplicationProfiles *applicationProfiles() const;
    void setApplicationProfiles(ApplicationProfiles *profiles);
    UnitFormatter::SpeedUnit speedUnit() const;
    State state() const;
    QString profile() const;
    void setProfile(const QString &profile);
    QString selectedApplicationProfile() const { return m_profileTransaction.selected(); }
    void setSelectedApplicationProfile(const QString &id);
    QVariantList profiles() const { return RouteProvider::profiles(); }
    Q_INVOKABLE QVariantList applicationRoutingProfiles() const;
    bool usesOfflineRouter() const { return RouteProvider::usesOfflineRouter(m_profileTransaction.router()); }
    bool fastProfile() const { return RouteProvider::profileSpeed(m_profileTransaction.router()) > 10; }
    bool supportsFastRouting() const { return RouteProvider::supportsFastRouting(m_profileTransaction.router()); }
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
    int routeAlternativeIndex() const { return m_result.m_alternatives.index(); }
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
    qsizetype routeEdge() const { return m_presentation.edge(); }
    qsizetype measuredRouteNode() const { return m_progressSession.measured().currentNode; }
    double pointAnnouncementRadius(double speed, int seconds) const;
    QList<double> simulationSpeeds() const;
    QList<qsizetype> simulationTrafficLights() const;
    bool guiding() const;
    bool guidancePaused() const { return m_calculationLifecycle.live().paused(); }
    bool arrivalPending() const { return m_calculationLifecycle.arrival.pending(); }
    QString arrivalError() const { return m_calculationLifecycle.arrival.error(); }
    bool resumePending() const { return m_recovery.pending(); }
    QString resumeProblem() const { return m_recovery.problem(); }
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
    bool voiceMuted() const override;
    void setVoiceMuted(bool muted) override;
    QString voiceProvider() const override;
    void setVoiceProvider(const QString &provider) override;
    QVariantList voiceProviders() const override;
    void setAvailableVoiceEngines(const QStringList &engines) override;
    bool speakStreetNames() const override;
    void setSpeakStreetNames(bool enabled) override;
    bool speakExitNumbers() const override;
    void setSpeakExitNumbers(bool enabled) override;
    bool turnByTurnDirections() const override;
    void setTurnByTurnDirections(bool enabled) override;
    int keepInforming() const override;
    void setKeepInforming(int minutes) override;
    bool speakGpsStatus() const override;
    void setSpeakGpsStatus(bool enabled) override;
    int spokenWarnings() const override;
    Q_INVOKABLE void setSpokenWarning(SpokenWarning warning, bool enabled);
    double speedLimitTolerance() const override;
    double minimumSpeedLimitTolerance() const override;
    double maximumSpeedLimitTolerance() const override;
    void setSpeedLimitTolerance(double value) override;
    void setSettings(QSettings &settings);
    QJsonArray avoidedRoadsForBackup() const;
    bool restoreAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error);
    QList<QPointF> stops() const;
    QList<QPointF> navigationTargets() const;
    bool hasDestination() const { return m_planning.targets.destinationSet() || (followingTrack() && !m_result.m_route.points.isEmpty()); }
    QGeoCoordinate routeStart() const;
    QList<QPointF> draftStops() const { return m_planning.draft.stops(); }
    Q_INVOKABLE QString draftStopName(const QPointF &point) const { return m_planning.draft.stopName(point); }
    QGeoCoordinate draftStart() const;
    QGeoCoordinate draftDestination() const;
    QGeoCoordinate nextTarget() const;
    QGeoCoordinate bearingTarget() const;
    QGeoCoordinate accessibilityDestination() const;
    QGeoCoordinate accessibilityDirectionTarget() const;
    const RouteProgress::Update *progressForFix(const QGeoPositionInfo &fix) const;
    void setTrackFromBeginning(bool enabled) override;
    void setTrackConnectRoutePointsStraight(bool enabled) override;
    void setTrackRecalculateReverse(bool enabled) override;
    void setTrackRouteConnections(bool enabled) override;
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
    void endTunnelEstimate() { m_gpsObservation.endTunnelEstimate(); }
    bool tunnelEstimateActive() const { return m_gpsObservation.tunnelEstimateActive(); }
    bool hasNewerGpsObservation() const { return m_gpsObservation.hasNewerObservation(); }
    void setSimulatedNavigation(bool simulated);
    QGeoPositionInfo estimateTunnelPosition(qint64 elapsedMs) const;
    void beginLinkedRoute(const NavigationLink &link, const QGeoPositionInfo &fix);
    bool followTrack(Tracks *tracks, int row, int segment, int route, const QGeoPositionInfo &fix,
                     quint64 *acceptedRevision = nullptr);
    Q_INVOKABLE bool isCurrentTrackSelection(const QString &revision) const;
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
    void speak(const QString &text);
    void playPointCue();
    void speakCommands(const QString &text, const QVariantList &commands);
    void stopSpeaking();
    void stopsChanged();
    void draftStopsChanged();
    void draftEndpointsChanged();
    void nextTargetChanged();

private:
    RoutingProfileTransaction m_profileTransaction;
    bool followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix, const QString &file,
                     quint64 *acceptedRevision = nullptr);
    enum class Reset { Stop, Clear, Restore, Plan, Replan };
    bool resetNavigation(Reset mode);
    bool recoveryCurrent(quint64 attempt);
    bool interruptRecovery();
    void applyProfile(const QString &profile, bool restoring, const QString &applicationId = {});
    AvoidedRoads::Context avoidedRoadsContext();
    void loadRoutingOptions(QSettings &settings);
    void reconcileApplicationRoutingProfile(const QString &preferred = {});
    void publishSelection();
    std::function<QString(const QString &)> m_maneuverRenderer;
    bool canEditRouteTargets() const;
    friend class RouteQuickActionTransaction;
    friend class MapViewTest;
    friend class SpokenManeuverTest;
    friend class AvoidedRoadRestoreTest;
    friend class OnlineEngineTest;
    friend class PublicTransportTest;
    friend class TrackTargetTest;
    QString formatDistance(double distance) const;
    QString guidanceText(const RouteProgress::Update &progress) const;
    void refreshUnits();
    void calculate(Reset mode = Reset::Plan);
    void startCalculation(std::optional<QPointF> rerouteStart = std::nullopt);
    void acceptCalculationResult(const RouteProvider::Route &result);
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
    void applyLinkedRoutingParameters(const NavigationLink &link);
    enum class OptionRefresh { Never, Always, Online, Gpx };
    void routingOptionChanged(OptionRefresh refresh = OptionRefresh::Always);
    void saveNavigation();
    void initializeGuidance(bool paused, bool restarting = true);
    std::optional<quint64> pauseGuidanceTransaction();
    void clearNavigation();
    void setArrivalPending(bool pending);

    CalculationLifecycle m_calculationLifecycle;
    QList<QUrl> m_maps;
    RoutePlanningSession m_planning;
    void publishPlanningChange(const RoutePlanningSession::Change &change);
    void notifyLiveStopsChanged();
    StopEditTransaction::Snapshot stopEditSnapshot() const;
    bool m_waitingForLinkedRouteFix = false;
    State m_state = Idle;
    quint64 m_resultPublication = 0;
    quint64 m_destinationChoicePublication = 0;
    RouteResult m_result;
    RouteAlarmGuidance m_alarmGuidance;
    NavigationRecovery::Session m_recovery;
    RouteProgressSession m_progressSession;
    RouteAnnouncements m_announcements;
    RouteDeviationAnnouncements m_deviationAnnouncements;
    bool m_turnAroundAnnounced = false;
    QSettings *m_settings = nullptr;
    RoutingOptionStore m_routingOptions;
    std::unique_ptr<RecalculationPreferences> m_recalculationPreferences;
    VoicePreferences m_voicePreferences;
    GpsObservation m_gpsObservation;
    bool m_simulatedNavigation = false;
    std::optional<qint64> m_lastSpokenAt;
    std::unique_ptr<NavigationDisplayPreferences> m_displayPreferences;
    QString m_autoFollowProfile;
    NavigationPresentation::State m_presentation;
    quint64 m_positionRevision = 0;
    QPointer<ApplicationProfiles> m_applicationProfiles;
    AvoidedRoads m_avoidedRoads;
};
