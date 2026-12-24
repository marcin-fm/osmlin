#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>

#include "RoutePlanner.h"
#include "settings/ApplicationProfiles.h"
#include "quick-actions/RouteQuickAction.h"
#include "options/NavigationDisplayPreferences.h"
#include "calculation/RerouteDirectionPolicy.h"
#include "RouteProjection.h"
#include "recovery/NavigationRecovery.h"
#include "options/SettingsProfileFlags.h"
#include "options/ApplicationRoutingSelection.h"
#include "announcements/VoicePreferences.h"
#include "presentation/RouteDuration.h"
#include "presentation/RouteOverview.h"
#include "presentation/NavigationPresentation.h"
#include "presentation/DirectionsPdfExport.h"
#include "provider/TrackReverseDestination.h"
#include "calculation/SimulationSpeedPolicy.h"

#include "tracks/Tracks.h"
#include "tracks/analysis/TrackAnalysisService.h"

#include <QLocale>
#include <QJsonArray>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QThread>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <iterator>
#include <limits>
#include <type_traits>
#include <utility>

static_assert(RoutePlanner::ZoomOff == 0 && RoutePlanner::ZoomClose == 1
              && RoutePlanner::ZoomFar == 2 && RoutePlanner::ZoomFarthest == 3);
static_assert(RoutePlanner::ArrivalEarly == 0 && RoutePlanner::ArrivalNormal == 1
              && RoutePlanner::ArrivalLate == 2 && RoutePlanner::ArrivalVeryLate == 3);

namespace {
QGeoCoordinate geoCoordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}

void notifyRoutingProfileSettingsChanged(RoutePlanner &planner)
{
    emit planner.autoFollowDelayChanged();
    emit planner.routingOptionsChanged();
    emit planner.avoidedRoadsChanged();
    emit planner.voiceMutedChanged();
    emit planner.voiceProviderChanged();
    emit planner.voiceProvidersChanged();
    emit planner.speakStreetNamesChanged();
    emit planner.speakExitNumbersChanged();
    emit planner.turnByTurnDirectionsChanged();
    emit planner.keepInformingChanged();
    emit planner.speakGpsStatusChanged();
}

}

RoutePlanner::RoutePlanner(QObject *parent) : QObject(parent), m_displayPreferences(std::make_unique<NavigationDisplayPreferences>()),
    m_calculation(this), m_avoidedRoads(this, avoidedRoadsContext())
{
    m_gpsObservation.connectLossClock(this, [this] {
            return m_guiding && !m_simulatedNavigation && !m_gpsObservation.tunnelEstimateActive()
                && !(m_progressSession.measured().remaining <= 0);
        }, [this] {
            emit gpsLocationLost();
            if (speakGpsStatus() && !voiceMuted() && voiceProvider() != QStringLiteral("disabled"))
                announceCommand(tr("GPS signal lost."), QStringLiteral("location_lost"));
        });
    connect(this, &RoutePlanner::speak, this, [this] { m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch(); });
    connect(this, &RoutePlanner::speakCommands, this, [this] { m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch(); });
    connect(this, &RoutePlanner::stopsChanged, this, &RoutePlanner::nextTargetChanged);
    connect(this, &RoutePlanner::routeChanged, this, &RoutePlanner::nextTargetChanged);
    connect(this, &RoutePlanner::guidanceChanged, this, &RoutePlanner::nextTargetChanged);
    connect(this, &RoutePlanner::guidanceChanged, this, &RoutePlanner::canAvoidRoadChanged);
    connect(&m_calculation, &RouteCalculationScheduler::replacementRequested, this, &RoutePlanner::calculate);
    connect(&m_calculation, &RouteCalculationScheduler::resultReady, this, [this](const RouteProvider::Route &result) {
        auto arrival = m_arrivalRecalculation.complete(!result.error.isEmpty());
        if (arrival.outcome == ArrivalRecalculation::Outcome::Rollback) {
            auto previous = std::move(*arrival.previous);
            m_route = std::move(previous.route);
            m_routeChoices = std::move(previous.alternatives);
            m_start = previous.start;
            m_trackApproach.replaceStart(previous.trackStart);
            const bool stopsChangedDuringRecalculation = m_stops != previous.stops;
            m_stops = std::move(previous.stops);
            m_guidanceCalculation.rollbackArrival();
            m_arrivalError = result.error;
            const auto generation = m_arrivalRecalculation.publicationGeneration();
            const auto guidanceGeneration = m_guidanceGeneration;
            const QPointer<RoutePlanner> alive(this);
            setState(Ready);
            if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
                || alive->m_guidanceGeneration != guidanceGeneration)
                return;
            emit routeChanged();
            if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
                || alive->m_guidanceGeneration != guidanceGeneration)
                return;
            if (stopsChangedDuringRecalculation)
                emit stopsChanged();
            if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
                || alive->m_guidanceGeneration != guidanceGeneration)
                return;
            setArrivalPending(true);
            return;
        }
        if (m_reroute.active()) {
            finishReroute(result);
            return;
        }
        m_route = result;
        m_routeChoices.clear();
        m_routeAlternativeIndex = 0;
        if (m_route.error.isEmpty() && !m_route.alternatives.isEmpty()) {
            auto alternatives = std::move(m_route.alternatives);
            m_routeChoices.append(m_route);
            m_routeChoices.append(alternatives);
        }
        m_transitIndex = 0;
        m_rerouteStopOffset = 0;
        const auto publication = ++m_resultPublication;
        const QPointer<RoutePlanner> alive(this);
        const auto current = [&] { return alive && alive->m_resultPublication == publication; };
        setState(m_route.error.isEmpty() ? Ready : Failed);
        if (!current())
            return;
        if (m_route.error.isEmpty())
            emit routeCalculationSucceeded();
        if (!current())
            return;
        emit routeChanged();
        if (!current())
            return;
        emit nextTargetChanged();
        if (!current())
            return;
        if (m_guidanceCalculation.resuming()) {
            const auto guidance = std::exchange(m_guidanceCalculation, GuidanceCalculation{});
            const auto fix = m_progressSession.latestFix();
            const bool quickAction = guidance.quickAction();
            if (m_state == Ready) {
                initializeGuidance(guidance.paused(), !quickAction);
                if (!current())
                    return;
                if (quickAction)
                    emit guidanceRouteChanged();
                if (!current())
                    return;
                if (quickAction && fix.isValid()) {
                    if (m_guiding)
                        updatePosition(fix);
                    else
                        m_progressSession.acceptFix(fix);
                }
            } else {
                if (quickAction) {
                    m_guiding = false;
                    m_guidancePaused = false;
                    emit guidanceChanged();
                    if (!current())
                        return;
                }
                if (m_settings && m_settings->contains(NavigationRecovery::activeRouteKey)) {
                    m_recovery.calculationFailed(m_route.error);
                    emit resumePendingChanged();
                }
            }
        }
    });
}

RoutePlanner::~RoutePlanner()
{
    m_avoidedRoads.waitForFinished();
    m_calculation.waitForFinished();
}

QVariantMap RoutePlanner::elevationChart() const
{
    if (m_state != Ready || !m_route.error.isEmpty() || publicTransport())
        return {};
    return TrackAnalysisService::routeChart(m_route.gpx.get());
}

ApplicationProfiles *RoutePlanner::applicationProfiles() const
{
    return m_applicationProfiles;
}

void RoutePlanner::setApplicationProfiles(ApplicationProfiles *profiles)
{
    if (m_applicationProfiles == profiles)
        return;
    if (m_applicationProfiles)
        disconnect(m_applicationProfiles, nullptr, this, nullptr);
    m_applicationProfiles = profiles;
    if (profiles)
        connect(profiles, &ApplicationProfiles::unitsChanged, this, &RoutePlanner::refreshUnits);
    if (profiles) {
        connect(profiles, &ApplicationProfiles::availabilityChanged, this, [this] {
            reconcileApplicationRoutingProfile(m_selectedApplicationProfile);
            emit applicationProfilesChanged();
        });
        reconcileApplicationRoutingProfile(m_settings
            ? m_settings->value(QStringLiteral("routing/selectedApplicationProfile")).toString()
            : m_selectedApplicationProfile);
    } else if (!m_selectedApplicationProfile.isEmpty()) {
        m_selectedApplicationProfile.clear();
        emit selectedApplicationProfileChanged();
    }
    emit applicationProfilesChanged();
    refreshUnits();
}

UnitFormatter::SpeedUnit RoutePlanner::speedUnit() const
{
    return m_applicationProfiles ? m_applicationProfiles->speedUnit() : UnitFormatter::KilometersPerHour;
}

QString RoutePlanner::formatDistance(double distance) const
{
    return UnitFormatter::distance(distance, m_applicationProfiles ? m_applicationProfiles->distanceUnit()
                                                                   : UnitFormatter::KilometersMeters);
}

QString RoutePlanner::guidanceText(const RouteProgress::Update &progress) const
{
    if (progress.arrived)
        return tr("You have arrived.");
    if (m_reroute.active())
        return tr("Recalculating route…");
    if (progress.turnAround && m_profile != RouteProvider::aircraftProfile)
        return tr("Make a U-turn when possible.");
    if (progress.offRoute)
        return tr("Off route");
    if (progress.instruction.isEmpty())
        return tr("Destination in %1").arg(formatDistance(progress.remaining));
    return tr("%1 in %2 · %3 remaining")
        .arg(progress.instruction, formatDistance(progress.nextTurn), formatDistance(progress.remaining));
}

void RoutePlanner::refreshUnits()
{
    if (m_guiding && m_progressSession.latestFix().isValid()) {
        updateNavigation(m_progressSession.latest(), m_progressSession.latestFix());
        const auto text = guidanceText(m_progressSession.latest());
        if (m_guidance != text) {
            m_guidance = text;
            emit guidanceChanged();
        }
    }
    emit routeChanged();
    emit unitsChanged();
}

RoutePlanner::State RoutePlanner::state() const
{
    return m_state;
}

QString RoutePlanner::profile() const
{
    return m_profile;
}

QVariantList RoutePlanner::applicationRoutingProfiles() const
{
    QVariantList result;
    for (const auto &choice : ApplicationRoutingSelection::supported(m_applicationProfiles)) {
        result.append(QVariantMap{{QStringLiteral("id"), choice.id},
                                  {QStringLiteral("name"), choice.name},
                                  {QStringLiteral("routingProfile"), choice.routingProfile}});
    }
    return result;
}

void RoutePlanner::reconcileApplicationRoutingProfile(const QString &preferred)
{
    if (m_applicationProfiles) {
        const auto choice = ApplicationRoutingSelection::preferred(
            ApplicationRoutingSelection::supported(m_applicationProfiles),
            preferred, m_applicationProfiles->active(), followingTrack());
        if (choice) {
            setSelectedApplicationProfile(choice->id);
            return;
        }
    }
    if (!m_selectedApplicationProfile.isEmpty()) {
        m_selectedApplicationProfile.clear();
        if (m_settings)
            m_settings->remove(QStringLiteral("routing/selectedApplicationProfile"));
        emit selectedApplicationProfileChanged();
    }
}

void RoutePlanner::setSelectedApplicationProfile(const QString &id)
{
    for (const auto &value : applicationRoutingProfiles()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("id")).toString() != id)
            continue;
        const auto router = row.value(QStringLiteral("routingProfile")).toString();
        if (followingTrack() && router == RouteProvider::transitProfile)
            return;
        const bool changed = m_selectedApplicationProfile != id;
        m_selectedApplicationProfile = id;
        if (m_settings)
            m_settings->setValue(QStringLiteral("routing/selectedApplicationProfile"), id);
        setProfile(router);
        if (changed)
            emit selectedApplicationProfileChanged();
        return;
    }
}

void RoutePlanner::setProfile(const QString &profile)
{
    if (!RouteProvider::supportsProfile(profile)
        || (followingTrack() && profile == RouteProvider::transitProfile))
        return;
    if (m_applicationProfiles) {
        const auto matching = ApplicationRoutingSelection::matching(
            ApplicationRoutingSelection::supported(m_applicationProfiles), profile,
            m_selectedApplicationProfile, m_applicationProfiles->active());
        if (matching != m_selectedApplicationProfile) {
            m_selectedApplicationProfile = matching;
            if (m_settings) {
                if (matching.isEmpty())
                    m_settings->remove(QStringLiteral("routing/selectedApplicationProfile"));
                else
                    m_settings->setValue(QStringLiteral("routing/selectedApplicationProfile"), matching);
            }
            emit selectedApplicationProfileChanged();
        }
    }
    if (m_profile == profile)
        return;
    m_avoidedRoads.discardLookup();
    m_profile = profile;
    emit profileChanged();
    emit autoZoomScaleChanged();
    notifyRoutingProfileSettingsChanged(*this);
    m_announcements.resetSpeedWarning();
    emit spokenWarningsChanged();
    emit speedLimitToleranceChanged();
    emit showArrivalTimeChanged();
    emit showIntermediateArrivalTimeChanged();
    emit arrivalDistanceChanged();
    emit snapToRoadChanged();
    emit alwaysShowSpeedLimitChanged();
    emit canAvoidRoadChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QVariantList RoutePlanner::routeAlternatives() const
{
    QVariantList choices;
    for (const auto &route : m_routeChoices)
        choices.append(QVariantMap{{QStringLiteral("label"), tr("%1 km · %2").arg(
            QLocale().toString(route.distance / 1000, 'f', 1),
            RoutePresentation::formatDuration(route.duration))}});
    return choices;
}

void RoutePlanner::setRouteAlternativeIndex(int index)
{
    if (m_guiding || m_guidancePaused || m_state != Ready || index < 0 || index >= m_routeChoices.size()
        || index == m_routeAlternativeIndex)
        return;
    ++m_resultPublication;
    m_routeAlternativeIndex = index;
    m_route = m_routeChoices.at(index);
    emit routeChanged();
}

bool RoutePlanner::snapToRoad() const
{
    return m_displayPreferences->snapToRoad(m_profile);
}

void RoutePlanner::setSnapToRoad(bool enabled)
{
    if (m_displayPreferences->setSnapToRoad(m_profile, enabled, m_settings))
        emit snapToRoadChanged();
}

QGeoPositionInfo RoutePlanner::displayPosition(const QGeoPositionInfo &fix, bool *snapped) const
{
    if (snapped)
        *snapped = false;
    const auto *progress = progressForFix(fix);
    if (!snapToRoad() || !progress || progress->offRoute || m_reroute.active()
        || progress->matchedEdge + 1 >= m_route.points.size())
        return fix;
    const auto projected = RouteProjection::ontoSegment(fix.coordinate(),
        m_route.points.at(progress->matchedEdge), m_route.points.at(progress->matchedEdge + 1)).coordinate;
    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const double tolerance = accuracy > 0 ? 30 + accuracy : 60;
    if (!projected.isValid() || fix.coordinate().distanceTo(projected) >= (fastProfile() ? tolerance : tolerance / 2))
        return fix;
    auto result = fix;
    result.setCoordinate(projected);
    if (snapped)
        *snapped = true;
    return result;
}

QString RoutePlanner::summary() const
{
    const auto unit = m_applicationProfiles ? m_applicationProfiles->distanceUnit() : UnitFormatter::KilometersMeters;
    return RoutePresentation::summary(m_route, transitItinerary(), unit);
}

QString RoutePlanner::error() const
{
    return m_route.error;
}

QString RoutePlanner::routeWarning() const
{
    return m_route.warning;
}

QVariantList RoutePlanner::steps() const
{
    const auto unit = m_applicationProfiles ? m_applicationProfiles->distanceUnit() : UnitFormatter::KilometersMeters;
    return RoutePresentation::steps(m_route, unit);
}

const QList<QPointF> &RoutePlanner::points() const
{
    return m_route.points;
}

const QList<RouteProvider::Alarm> &RoutePlanner::alarms() const
{
    return m_route.alarms;
}

double RoutePlanner::distanceToRoutePoint(qsizetype point) const
{
    return m_progressSession.matcher().distanceToPoint(m_progressSession.measured(), point);
}


QList<double> RoutePlanner::simulationSpeeds() const
{
    QList<double> speedLimits;
    speedLimits.reserve(std::max<qsizetype>(0, m_route.points.size() - 1));
    for (qsizetype edge = 0; edge + 1 < m_route.points.size(); ++edge)
        speedLimits.append(m_route.maximumSpeedAt(edge));
    return SimulationSpeedPolicy::edgeSpeeds(m_route.points, m_route.edgeTimes, speedLimits,
                                               RouteProvider::profileSpeed(m_profile));
}

QList<qsizetype> RoutePlanner::simulationTrafficLights() const
{
    return m_route.trafficLights;
}

bool RoutePlanner::guiding() const
{
    return m_guiding;
}

QString RoutePlanner::guidance() const
{
    return m_guidance;
}

QVariantMap RoutePlanner::navigation() const
{
    return m_navigation;
}

bool RoutePlanner::showArrivalTime() const
{
    return m_displayPreferences->showArrivalTime(m_profile);
}

RoutePlanner::ArrivalDistance RoutePlanner::arrivalDistance() const
{
    return ArrivalDistance(m_displayPreferences->arrivalDistance(m_profile, autoFollowProfile()));
}

void RoutePlanner::setArrivalDistance(ArrivalDistance choice)
{
    if (m_displayPreferences->setArrivalDistance(m_profile, autoFollowProfile(), int(choice), m_settings))
        emit arrivalDistanceChanged();
}


void RoutePlanner::setShowArrivalTime(bool show)
{
    if (m_displayPreferences->setShowArrivalTime(m_profile, show, m_settings))
        emit showArrivalTimeChanged();
}

bool RoutePlanner::showIntermediateArrivalTime() const
{
    return m_displayPreferences->showIntermediateArrivalTime(m_profile);
}

void RoutePlanner::setShowIntermediateArrivalTime(bool show)
{
    if (m_displayPreferences->setShowIntermediateArrivalTime(m_profile, show, m_settings))
        emit showIntermediateArrivalTimeChanged();
}

void RoutePlanner::setVoiceProvider(const QString &provider)
{
    if (!m_voicePreferences.acceptsProvider(provider, m_voiceEngines, m_profile, autoFollowProfile()))
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voicePreferences.setProvider(autoFollowProfile(), provider, m_settings);
    emit stopSpeaking();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
}

void RoutePlanner::setAvailableVoiceEngines(const QStringList &engines)
{
    if (m_voiceEngines == engines)
        return;
    m_voiceEngines = engines;
    emit voiceProvidersChanged();
}

QVariantList RoutePlanner::voiceProviders() const
{
    QVariantList result = {
        QVariantMap{{QStringLiteral("value"), QStringLiteral("auto")}, {QStringLiteral("label"), tr("Automatic")}},
        QVariantMap{{QStringLiteral("value"), QStringLiteral("disabled")}, {QStringLiteral("label"), tr("Do not use")}}
    };
    for (const auto &name : m_voiceEngines)
        result.append(QVariantMap{{QStringLiteral("value"), name}, {QStringLiteral("label"), name}});
    if (voiceProvider() != QStringLiteral("auto") && voiceProvider() != QStringLiteral("disabled")
        && !m_voiceEngines.contains(voiceProvider()))
        result.append(QVariantMap{{QStringLiteral("value"), voiceProvider()},
                                  {QStringLiteral("label"), tr("%1 (unavailable)").arg(voiceProvider())}});
    return result;
}

double RoutePlanner::speedLimitTolerance() const
{
    return m_displayPreferences->speedLimitTolerance(m_profile, autoFollowProfile());
}

double RoutePlanner::minimumSpeedLimitTolerance() const
{
    return std::max(-10.0, -RouteProvider::profileSpeed(m_profile) * 1.8);
}

double RoutePlanner::maximumSpeedLimitTolerance() const
{
    return std::min(20.0, RouteProvider::profileSpeed(m_profile) * 3.6);
}

void RoutePlanner::setSpeedLimitTolerance(double value)
{
    if (m_displayPreferences->setSpeedLimitTolerance(m_profile, autoFollowProfile(), value,
            minimumSpeedLimitTolerance(), maximumSpeedLimitTolerance(), m_settings,
            [this] { m_announcements.clearPendingSpeedWarning(); }))
        emit speedLimitToleranceChanged();
}

bool RoutePlanner::alwaysShowSpeedLimit() const
{
    return m_displayPreferences->alwaysShowSpeedLimit(m_profile, autoFollowProfile());
}

void RoutePlanner::setAlwaysShowSpeedLimit(bool always)
{
    if (m_displayPreferences->setAlwaysShowSpeedLimit(m_profile, autoFollowProfile(), always, m_settings))
        emit alwaysShowSpeedLimitChanged();
}

RoutePlanner::AutoZoomScale RoutePlanner::autoZoomScale() const
{
    return AutoZoomScale(m_displayPreferences->autoZoomScale(m_profile));
}

int RoutePlanner::autoFollowDelay() const
{
    return m_displayPreferences->autoFollowDelay(m_profile, autoFollowProfile());
}

QString RoutePlanner::autoFollowProfile() const
{
    return m_autoFollowProfile.isEmpty() ? m_profile : m_autoFollowProfile;
}

void RoutePlanner::setAutoFollowProfile(const QString &profile)
{
    if (m_autoFollowProfile == profile)
        return;
    m_autoFollowProfile = profile;
    emit stopSpeaking();
    m_announcements.resetSpeedWarning();
    emit autoFollowDelayChanged();
    emit voiceMutedChanged();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
    emit speakStreetNamesChanged();
    emit speakExitNumbersChanged();
    emit turnByTurnDirectionsChanged();
    emit keepInformingChanged();
    emit speakGpsStatusChanged();
    emit spokenWarningsChanged();
    emit speedLimitToleranceChanged();
    emit arrivalDistanceChanged();
    emit alwaysShowSpeedLimitChanged();
}

void RoutePlanner::setAutoFollowDelay(int seconds)
{
    if (m_displayPreferences->setAutoFollowDelay(m_profile, autoFollowProfile(), seconds, m_settings))
        emit autoFollowDelayChanged();
}

void RoutePlanner::setAutoZoomScale(AutoZoomScale scale)
{
    if (m_displayPreferences->setAutoZoomScale(m_profile, int(scale), m_settings))
        emit autoZoomScaleChanged();
}

void RoutePlanner::toggleQuickActionAutoZoom()
{
    if (m_displayPreferences->toggleAutoZoom(m_profile, m_settings))
        emit autoZoomScaleChanged();
}

int RoutePlanner::manualZoomPauseMs() const
{
    return m_profile == QLatin1String("car") || m_profile == QLatin1String("truck")
        || m_profile == QLatin1String("motorcycle") || m_profile == QLatin1String("bicycle") ? 15000 : 4500;
}

std::optional<NavigationZoom::Maneuver> RoutePlanner::autoZoomManeuver() const
{
    if (!m_guiding || m_progressSession.latest().offRoute || m_progressSession.latest().arrived || m_progressSession.latest().immediateStep < 0)
        return {};
    return NavigationZoom::Maneuver{m_progressSession.latest().immediateStep, m_progressSession.latest().nextTurn};
}

void RoutePlanner::setVoiceMuted(bool muted)
{
    if (muted == voiceMuted())
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voicePreferences.setFlag(VoicePreferences::Muted, m_profile, autoFollowProfile(), muted, m_settings);
    if (muted)
        emit stopSpeaking();
    emit voiceMutedChanged();
}

void RoutePlanner::setSettings(QSettings &settings)
{
    m_settings = &settings;
    if (m_applicationProfiles)
        reconcileApplicationRoutingProfile(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString());
    m_recovery.load(settings.contains(NavigationRecovery::activeRouteKey));
    emit resumePendingChanged();
    m_trackFromBeginning = settings.value(QStringLiteral("routing/gpxPassWholeRoute"), false).toBool();
    m_trackRouteConnections = settings.value(QStringLiteral("routing/gpxCalculateRouteParts"), true).toBool();
    m_trackRecalculateReverse = settings.value(QStringLiteral("routing/gpxRecalculateReverse"), true).toBool();
    loadRoutingOptions(settings);
    m_voicePreferences.load(settings);
    m_displayPreferences->load(settings);
    notifyRoutingProfileSettingsChanged(*this);
    emit spokenWarningsChanged();
    emit speedLimitToleranceChanged();
    emit showArrivalTimeChanged();
    emit showIntermediateArrivalTimeChanged();
    emit alwaysShowSpeedLimitChanged();
    emit autoZoomScaleChanged();
    emit arrivalDistanceChanged();
    emit snapToRoadChanged();
    emit trackFromBeginningChanged();
    emit trackRouteConnectionsChanged();
    emit trackReverseStrategyChanged();
}

QList<QPointF> RoutePlanner::stops() const
{
    return (m_guiding || m_guidancePaused) ? m_stops.sliced(std::min(m_passedStops, m_stops.size())) : m_stops;
}

QList<QPointF> RoutePlanner::navigationTargets() const
{
    auto targets = stops();
    if (m_destinationSet)
        targets.append(m_end);
    return targets;
}

const RouteProgress::Update *RoutePlanner::progressForFix(const QGeoPositionInfo &fix) const
{
    return m_guiding && m_progressSession.progressFix() == fix && m_progressSession.latest().matchedEdge >= 0
        ? &m_progressSession.latest() : nullptr;
}

QGeoCoordinate RoutePlanner::nextTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_passedStops : 0;
    if (nextStop < m_stops.size())
        return geoCoordinate(m_stops.at(nextStop));
    return accessibilityDestination();
}

QGeoCoordinate RoutePlanner::bearingTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_passedStops : 0;
    if (nextStop < m_stops.size())
        return geoCoordinate(m_stops.at(nextStop));
    return m_destinationSet ? geoCoordinate(m_end) : QGeoCoordinate();
}

QGeoCoordinate RoutePlanner::routeStart() const
{
    if (!m_destinationSet || m_state == Idle || m_state == PickStart || followingTrack())
        return {};
    return geoCoordinate(m_start);
}

QGeoCoordinate RoutePlanner::accessibilityDestination() const
{
    if (m_destinationSet)
        return geoCoordinate(m_end);
    if (followingTrack() && !m_route.points.isEmpty()) {
        const auto &point = m_route.points.constLast();
        return geoCoordinate(point);
    }
    return {};
}

QGeoCoordinate RoutePlanner::accessibilityDirectionTarget() const
{
    if (!m_guiding)
        return accessibilityDestination();
    const auto step = m_progressSession.latest().immediateStep;
    if (step < 0 || step >= m_route.steps.size())
        return {};
    return geoCoordinate(m_route.steps.at(step).location);
}

bool RoutePlanner::followingTrack() const
{
    return bool(m_track.document);
}

bool RoutePlanner::trackUsesRoutePoints() const
{
    return m_track.usesRoutePoints();
}

bool RoutePlanner::trackHasSavedRoute() const
{
    return m_track.hasSavedRoute();
}

void RoutePlanner::setTrackRecalculateReverse(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackRecalculateReverse == enabled)
        return;
    m_trackRecalculateReverse = enabled;
    m_track.recalculateReverseRoute = enabled;
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/gpxRecalculateReverse"), enabled);
    emit trackReverseStrategyChanged();
    if (followingTrack() && m_track.reverse && trackHasSavedRoute())
        calculate();
}

void RoutePlanner::setTrackConnectRoutePointsStraight(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_track.connectRoutePointsStraight == enabled)
        return;
    m_track.connectRoutePointsStraight = enabled;
    emit trackConnectRoutePointsStraightChanged();
    if (followingTrack())
        calculate();
}

void RoutePlanner::setTrackFromBeginning(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackFromBeginning == enabled)
        return;
    m_trackFromBeginning = enabled;
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/gpxPassWholeRoute"), enabled);
    emit trackFromBeginningChanged();
    if (followingTrack())
        calculate();
}

void RoutePlanner::setTrackRouteConnections(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackRouteConnections == enabled)
        return;
    m_trackRouteConnections = enabled;
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/gpxCalculateRouteParts"), enabled);
    emit trackRouteConnectionsChanged();
    if (followingTrack())
        calculate();
}

bool RoutePlanner::canSaveTrack() const
{
    return m_state == Ready && bool(m_route.gpx);
}

void RoutePlanner::clearNavigation()
{
    if (m_settings)
        m_settings->remove(NavigationRecovery::activeRouteKey);
}

void RoutePlanner::saveNavigation()
{
    if (!m_settings || (!m_guiding && !m_guidancePaused))
        return;
    NavigationRecovery::SavedNavigation state;
    state.profile = m_profile;
    state.paused = m_guidancePaused;
    state.followingTrack = followingTrack();
    if (state.followingTrack) {
        state.trackFile = m_trackFile;
        state.segment = m_track.segment;
        state.route = m_track.route;
        state.reverse = m_track.reverse;
        state.fromBeginning = m_trackFromBeginning;
        state.routeConnections = m_trackRouteConnections;
        state.connectRoutePointsStraight = m_track.connectRoutePointsStraight;
        state.remaining = m_trackApproach.savedRemaining();
        if (!m_destinationSet && !m_route.points.isEmpty())
            state.trackDestination = m_route.points.constLast();
    }
    if (m_destinationSet) {
        state.destination = m_end;
        for (qsizetype i = m_passedStops; i < m_stops.size(); ++i)
            state.stops.append(m_stops.at(i));
    }
    const auto saved = NavigationRecovery::serialize(state);
    if (!saved) {
        clearNavigation();
        return;
    }
    m_settings->setValue(NavigationRecovery::activeRouteKey, *saved);
    m_settings->sync();
}

void RoutePlanner::restoreNavigation(Tracks *tracks, const QGeoPositionInfo &fix)
{
    if (!m_recovery.pending() || !m_settings)
        return;
    m_recovery.remember(tracks, fix);
    const auto saved = m_settings->value(NavigationRecovery::activeRouteKey).toMap();
    auto assessment = NavigationRecovery::assess(saved, tracks, fix, !m_maps.isEmpty());
    const auto profile = saved.value(QStringLiteral("profile")).toString();
    const auto file = saved.value(QStringLiteral("track")).toString();
    const auto destination = saved.value(QStringLiteral("destination"));
    auto document = std::move(assessment.document);
    QString problem;
    switch (assessment.problem) {
    case NavigationRecovery::Problem::None: break;
    case NavigationRecovery::Problem::Invalid: problem = tr("Saved navigation data is invalid."); break;
    case NavigationRecovery::Problem::TrackUnavailable: problem = tr("The saved track is unavailable."); break;
    case NavigationRecovery::Problem::WaitingForLocation: problem = tr("Waiting for your location."); break;
    case NavigationRecovery::Problem::TrackCannotOpen: problem = tr("The saved track could not be opened."); break;
    case NavigationRecovery::Problem::OfflineMapsUnavailable: problem = tr("Offline maps are unavailable."); break;
    }
    QPointer<RoutePlanner> guard(this);
    if (!m_recovery.acceptAssessment(problem, assessment.blocked, [this, &guard] {
            emit resumePendingChanged();
            return !guard.isNull();
        }))
        return;
    clear();
    setProfile(profile);
    m_settings->setValue(NavigationRecovery::activeRouteKey, saved);
    m_settings->sync();
    m_guidanceCalculation.restore(saved.value(QStringLiteral("paused")).toBool());
    if (document) {
        RouteProvider::TrackSelection selection{std::move(document),
            saved.value(QStringLiteral("segment")).toInt(), saved.value(QStringLiteral("route")).toInt(),
            saved.value(QStringLiteral("reverse")).toBool()};
        selection.connectRoutePointsStraight = saved.value(QStringLiteral("connectRoutePointsStraight"), false).toBool();
        selection.recalculateReverseRoute = m_trackRecalculateReverse;
        m_trackFromBeginning = saved.value(QStringLiteral("fromBeginning"), m_trackFromBeginning).toBool();
        m_trackRouteConnections = saved.value(QStringLiteral("routeConnections"), m_trackRouteConnections).toBool();
        emit trackFromBeginningChanged();
        emit trackRouteConnectionsChanged();
        m_track = std::move(selection);
        if (saved.value(QStringLiteral("trackTargets")).toBool()) {
            m_end = destination.toPointF();
            m_destinationSet = true;
            for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
                m_stops.append(stop.toPointF());
            emit stopsChanged();
        }
        m_trackApproach.replaceStart(fix);
        m_trackFile = file;
        m_trackApproach.restoreRemaining(saved.value(QStringLiteral("remaining")));
        emit trackSelectionChanged();
        emit trackChanged();
        emit trackConnectRoutePointsStraightChanged();
        calculate();
    } else {
        m_start = {fix.coordinate().longitude(), fix.coordinate().latitude()};
        m_end = destination.toPointF();
        m_destinationSet = true;
        for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
            m_stops.append(stop.toPointF());
        emit stopsChanged();
        calculate();
    }
}

void RoutePlanner::resumeSavedNavigation()
{
    if (!m_recovery.requestResume())
        return;
    restoreNavigation(m_recovery.tracks(), m_recovery.fix());
}

void RoutePlanner::discardSavedNavigation()
{
    if (m_recovery.pending())
        clear();
}

void RoutePlanner::startGuidance()
{
    if (m_state != Ready || m_guiding || publicTransport())
        return;
    ++m_resultPublication;
    if (!m_guidancePaused) {
        initializeGuidance(false);
        return;
    }

    m_arrivalRecalculation.invalidatePublication();
    m_guidancePaused = false;
    m_guiding = true;
    m_guidance = tr("Waiting for your location…");
    m_announcements.resetRecalculation();
    m_announcements.resetSpeedWarning();
    saveNavigation();
    emit guidanceChanged();
    emit guidanceResumed();
    if (m_guiding && m_progressSession.latestFix().isValid())
        updatePosition(m_progressSession.latestFix());
}

void RoutePlanner::initializeGuidance(bool paused, bool restarting)
{
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch();
    setArrivalPending(false);
    if (!current())
        return;
    m_avoidedRoads.discardLookup();
    m_progressSession.initialize(m_route, m_stops.sliced(std::min(m_rerouteStopOffset, m_stops.size())));
    m_trackApproach.checkpoint(m_route.distance);
    m_announcements.reset();
    m_announcements.resetSpeedWarning();
    m_announcements.resetRecalculation();
    resetRouteWarnings();
    m_deviationRepeatAfter = 0;
    emit stopSpeaking();
    if (!current())
        return;
    m_passedStops = m_rerouteStopOffset;
    m_reroute.resetRetry();
    m_guiding = !paused;
    m_guidancePaused = paused;
    saveNavigation();
    setRouteEdge(-1);
    if (!current())
        return;
    m_guidance = paused ? tr("Navigation paused") : tr("Waiting for your location…");
    emit guidanceChanged();
    if (!current())
        return;
    if (!paused) {
        if (restarting)
            emit guidanceStarted();
        if (!current())
            return;
        announceRoute(false);
    }
}

void RoutePlanner::pauseGuidance()
{
    if (!m_guiding || m_arrivalPending)
        return;
    ++m_resultPublication;
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_guiding = false;
    m_guidancePaused = true;
    m_guidanceCalculation.pause();
    m_reroute.cancel(m_calculation);
    if (!m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
    }
    m_guidance = tr("Navigation paused");
    emit stopSpeaking();
    saveNavigation();
    emit guidanceChanged();
}

void RoutePlanner::stopGuidance()
{
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    m_arrivalRecalculation.cancel();
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_arrivalError.clear();
    setArrivalPending(false);
    if (!current())
        return;
    m_recovery.cancel();
    emit resumePendingChanged();
    if (!current())
        return;
    if (m_guidanceCalculation.resuming()) {
        m_guidanceCalculation = {};
        m_calculation.cancelPendingAndDiscard();
        if (m_state == Calculating)
            setState(Idle);
        if (!current())
            return;
    }
    clearNavigation();
    if ((m_guiding || m_guidancePaused) && m_passedStops > 0) {
        m_stops = stops();
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        emit stopsChanged();
        if (!current())
            return;
    }
    if (!m_guiding && !m_guidancePaused && m_guidance.isEmpty())
        return;
    m_guiding = false;
    m_guidancePaused = false;
    setRouteEdge(-1);
    if (!current())
        return;
    emit stopSpeaking();
    if (!current())
        return;
    m_reroute.cancel(m_calculation);
    m_guidance.clear();
    if (!m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
        if (!current())
            return;
    }
    emit guidanceChanged();
}

void RoutePlanner::setArrivalPending(bool pending)
{
    if (m_arrivalPending == pending)
        return;
    m_arrivalPending = pending;
    emit arrivalPendingChanged();
}

void RoutePlanner::finishArrival()
{
    if (m_arrivalPending)
        clear();
}

void RoutePlanner::continueAfterArrival()
{
    m_arrivalRecalculation.invalidatePublication();
    m_arrivalError.clear();
    setArrivalPending(false);
}

void RoutePlanner::recalculateAfterArrival()
{
    if (!m_arrivalRecalculation.begin(m_arrivalPending, m_destinationSet || followingTrack(),
                                      m_progressSession.latestFix().isValid(),
                                      {m_route, m_routeChoices, m_start, m_trackApproach.start(), m_stops}))
        return;
    ++m_resultPublication;
    m_arrivalError.clear();
    setArrivalPending(false);
    if (followingTrack())
        m_trackApproach.replaceStart(m_progressSession.latestFix());
    else
        m_start = {m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()};
    if (m_passedStops > 0) {
        m_stops = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
        emit stopsChanged();
    }
    m_guidanceCalculation.afterArrival();
    calculate();
}

bool RoutePlanner::saveTrack(Tracks *tracks, const QString &name, bool shown)
{
    return tracks && canSaveTrack() && tracks->saveRoute(*m_route.gpx, name, shown);
}

bool RoutePlanner::exportDirections(const QUrl &file) const
{
    const auto directions = steps();
    return DirectionsPdfExport::save(file, directions, [this] { return publicTransport(); },
                                   [this] { return summary(); });
}

bool RoutePlanner::followTrack(Tracks *tracks, int row, int segment, int route, const QGeoPositionInfo &fix)
{
    const auto file = tracks ? tracks->fileName(row) : QString();
    if (!followTrack({tracks ? tracks->document(row) : nullptr, segment, route}, fix))
        return false;
    m_trackFile = file;
    return true;
}

QList<RouteProximity::Place> RoutePlanner::trackWaypoints() const
{
    QList<RouteProximity::Place> result;
    if (!m_track.document)
        return result;
    for (qsizetype i = 0; i < m_track.document->points.size(); ++i) {
        const auto &point = m_track.document->points.at(i);
        const auto &position = point->position;
        if (QGeoCoordinate(position.latitude, position.longitude).isValid())
            result.append({point->name, point->type, {position.longitude, position.latitude}, point->description, i});
    }
    return result;
}

bool RoutePlanner::followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix)
{
    selection.recalculateReverseRoute = m_trackRecalculateReverse;
    if (!RouteProvider::hasNavigableTrackSelection(selection))
        return false;
    clear();
    if (publicTransport())
        setProfile(QStringLiteral("pedestrian"));
    m_track = std::move(selection);
    m_trackApproach.replaceStart(fix);
    emit trackSelectionChanged();
    emit trackChanged();
    emit trackConnectRoutePointsStraightChanged();
    calculate();
    return true;
}

QGeoPositionInfo RoutePlanner::estimateTunnelPosition(qint64 elapsedMs) const
{
    if (!m_guiding || m_reroute.active())
        return {};
    return m_progressSession.matcher().estimateInTunnel(m_progressSession.latestFix(), m_progressSession.measured(), m_route, elapsedMs);
}

void RoutePlanner::setSimulatedNavigation(bool simulated)
{
    m_simulatedNavigation = simulated;
    if (simulated)
        resetGpsObservation();
}

bool RoutePlanner::isRoutingFixAccurate(const QGeoPositionInfo &fix)
{
    return GpsObservation::accurate(fix);
}

void RoutePlanner::resetGpsObservation()
{
    m_gpsObservation.reset();
}

void RoutePlanner::updatePosition(const QGeoPositionInfo &fix, bool estimated)
{
    if (!estimated && m_waitingForLinkedRouteFix && fix.isValid())
        choosePoint({fix.coordinate().longitude(), fix.coordinate().latitude()});
    if (!fix.isValid())
        return;
    if (m_guidanceCalculation.quickAction()) {
        if (!estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
            m_progressSession.acceptFix(fix);
        return;
    }
    m_gpsObservation.observe(fix, estimated);
    if (m_guidancePaused && !estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
        m_progressSession.acceptFix(fix);
    if (!m_guiding)
        return;

    // OsmAndLocationProvider only schedules loss checks and announces recovery
    // for measured fixes with absent accuracy or horizontal accuracy below 50 m.
    const bool accurateForGpsStatus = isRoutingFixAccurate(fix);
    if (!estimated && !m_simulatedNavigation && accurateForGpsStatus) {
        m_gpsObservation.schedule(fix, [this] {
            if (m_progressSession.measured().remaining > 0 && speakGpsStatus() && !voiceMuted()
                && voiceProvider() != QStringLiteral("disabled"))
                announceCommand(tr("GPS signal recovered."), QStringLiteral("location_recovered"));
        });
    }
    if (!estimated && !m_simulatedNavigation && !accurateForGpsStatus)
        return;
    const auto &progress = m_progressSession.advance(fix, estimated, m_route,
                                                      arrivalRadius(), routeRecalculationDistance());
    const auto previousPassedStops = m_passedStops;
    if (!progress.offRoute) {
        if (!estimated)
            setRouteEdge(std::max(m_routeEdge, progress.matchedEdge));
        if (followingTrack()) {
            // Persist measured progress even within the same edge: a long GPX
            // segment may otherwise resume far behind the last position.  An
            // estimated fix must never replace the last measured checkpoint.
            if (!estimated) {
                m_trackApproach.checkpoint(progress.remaining);
                saveNavigation();
            }
        }
        if (!estimated)
            m_passedStops = std::max(m_passedStops, m_rerouteStopOffset + progress.passedStops);
    }
    if (m_passedStops != previousPassedStops)
        saveNavigation();
    if (m_passedStops != previousPassedStops) {
        emit nextTargetChanged();
        emit stopsChanged();
        emit intermediateArrived();
    }
    // Stops are stored as coordinates only, so there is no speakable point name.
    // Combine simultaneous arrivals: stopping speech for the destination or a
    // subsequent maneuver must not interrupt the intermediate announcement.
    QStringList arrivals;
    QVariantList arrivalCommands;
    if (!voiceMuted() && voiceProvider() != QStringLiteral("disabled")) {
        for (auto i = previousPassedStops; i < m_passedStops; ++i) {
            arrivals.append(tr("Intermediate destination reached."));
            arrivalCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("reached_intermediate")},
                                           {QStringLiteral("args"), QVariantList{QString()}}};
        }
        if (progress.arrived) {
            arrivals.append(tr("You have arrived."));
            arrivalCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("reached_destination")},
                                           {QStringLiteral("args"), QVariantList{QString()}}};
        }
    }
    if (progress.arrived) {
        clearNavigation();
        m_reroute.cancel(m_calculation);
        m_guiding = false;
        if (m_passedStops > 0) {
            m_stops = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
            m_passedStops = 0;
            m_rerouteStopOffset = 0;
            emit stopsChanged();
        }
        setRouteEdge(-1);
        emit stopSpeaking();
        if (!publicTransport() && (m_destinationSet || followingTrack()))
            setArrivalPending(true);
    } else if (m_reroute.begin(estimated, progress.offRoute, offRouteRecalculation(),
                               progress.wrongDirection, wrongDirectionRecalculation(),
                               m_profile == RouteProvider::aircraftProfile, m_calculation)) {
        const auto location = fix.coordinate();
        startCalculation({location.longitude(), location.latitude()});
    }
    const auto guidance = guidanceText(progress);
    if (!estimated)
        m_announcements.observeRouteFollowing(fix.timestamp().toMSecsSinceEpoch(),
            !progress.arrived && !progress.offRoute && !progress.wrongDirection && !m_reroute.active());
    if (!arrivals.isEmpty()) {
        const auto text = arrivals.join(QLatin1Char(' '));
        if (voiceProvider().startsWith(QLatin1String("recorded:")))
            emit speakCommands(text, arrivalCommands);
        else
            emit speak(text);
    }
    if (!estimated && !progress.arrived)
        announceDeviation(progress, fix.timestamp().toMSecsSinceEpoch());
    if (progress.turnAround && !progress.arrived && !m_turnAroundAnnounced
        && m_profile != RouteProvider::aircraftProfile && !m_reroute.active()
        && !voiceMuted() && voiceProvider() != QStringLiteral("disabled")) {
        m_turnAroundAnnounced = true;
        emit stopSpeaking();
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
    } else if (!estimated && !progress.turnAround) {
        m_turnAroundAnnounced = false;
    }
    if (m_passedStops == previousPassedStops && !progress.arrived && !progress.offRoute
        && !progress.wrongDirection && !progress.turnAround && !m_reroute.active()) {
        announce(progress, fix);
        announceWarnings(progress, fix);
        if (!estimated)
            emit measuredRouteProgress(fix);
    }
    updateNavigation(progress, fix);
    if (m_guidance != guidance || progress.arrived) {
        m_guidance = guidance;
        emit guidanceChanged();
    }
}

void RoutePlanner::setRouteEdge(qsizetype edge)
{
    if (m_routeEdge == edge)
        return;
    m_routeEdge = edge;
    emit routeEdgeChanged();
}

void RoutePlanner::updateNavigation(const RouteProgress::Update &progress, const QGeoPositionInfo &fix)
{
    const NavigationPresentation::Preferences preferences{
        [this] { return speedUnit(); },
        [this] { return m_applicationProfiles ? m_applicationProfiles->distanceUnit() : UnitFormatter::KilometersMeters; },
        [this] { return speedLimitTolerance(); },
        [this] { return alwaysShowSpeedLimit(); },
        [this] { return fastProfile(); }
    };
    auto navigation = NavigationPresentation::build(
        m_route, progress, fix, m_guiding, m_reroute.active(),
        m_track.document && m_track.document->creator != QStringLiteral("OsmAndRouterV2"), preferences);
    if (m_navigation != navigation) {
        m_navigation = std::move(navigation);
        emit navigationChanged();
    }
}

void RoutePlanner::repeatDirection()
{
    if (!m_guiding || !m_progressSession.latestFix().isValid() || m_progressSession.latest().offRoute
        || voiceMuted() || voiceProvider() == QStringLiteral("disabled"))
        return;
    if (m_turnAroundAnnounced) {
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
        return;
    }
    // A manual repeat uses the profile's default speed for prompt timing.
    announce(m_progressSession.latest(), QGeoPositionInfo(), true);
}







void RoutePlanner::finishReroute(RouteProvider::Route route)
{
    const auto guidanceGeneration = m_guidanceGeneration;
    const auto completion = m_reroute.complete(m_passedStops, m_calculation.generation());
    if (completion.obsolete) {
        // A changed target list must not inherit the obsolete request's delay.
        updatePosition(m_progressSession.latestFix());
        return;
    }
    if (route.error.isEmpty() && route.points.size() < 2)
        route.error = tr("Empty route calculated.");
    const QString failure = route.error;
    if (route.error.isEmpty() && m_reroute.requestedStops() == m_passedStops) {
        const bool againstMovement = RerouteDirectionPolicy::isAgainstMovement(route, m_progressSession.latestFix());
        if (againstMovement)
            m_reroute.againstMovement();
        m_route = std::move(route);
        m_rerouteStopOffset = m_reroute.requestedStops();
        m_progressSession.reroute(m_route, m_stops.sliced(std::min(m_rerouteStopOffset, m_stops.size())));
        setRouteEdge(-1);
        m_announcements.reset();
        resetRouteWarnings();
        emit stopSpeaking();
        emit routeCalculationSucceeded();
        emit routeChanged();
        m_deviationRepeatAfter = 0;
        if (m_announcements.recalculationDue(m_progressSession.latestFix().timestamp().toMSecsSinceEpoch(), againstMovement))
            announceRoute(true);
    }
    updatePosition(m_progressSession.latestFix());
    if (!failure.isEmpty() && m_guiding && m_guidanceGeneration == guidanceGeneration
        && m_reroute.mayReport(completion, m_passedStops, m_calculation.generation()))
        emit rerouteFailed(failure);
}

void RoutePlanner::setMaps(const QList<QUrl> &maps)
{
    if (m_maps == maps)
        return;
    m_avoidedRoads.discardLookup();
    const bool coverageRemoved = std::any_of(m_maps.cbegin(), m_maps.cend(), [&maps](const auto &oldMap) {
        return !maps.contains(oldMap);
    });
    m_maps = maps;
    emit canAvoidRoadChanged();
    if (coverageRemoved && !m_recovery.pending() && m_profile != RouteProvider::aircraftProfile)
        clear();
}

void RoutePlanner::choosePoint(const QPointF &point)
{
    if (!geoCoordinate(point).isValid())
        return;
    if (m_state == PickStart) {
        m_waitingForLinkedRouteFix = false;
        m_start = point;
        if (m_destinationSet)
            calculate();
        else
            setState(PickDestination);
    } else if (m_state == PickDestination) {
        m_end = point;
        m_destinationSet = true;
        emit navigationTargetSelected(point);
        emit nextTargetChanged();
        calculate();
    }
}

void RoutePlanner::begin()
{
    clear();
    setState(PickStart);
}

void RoutePlanner::beginFrom(const QPointF &point)
{
    begin();
    choosePoint(point);
}

void RoutePlanner::beginTo(const QPointF &point, const QGeoPositionInfo &fix, const QString &name, bool address)
{
    if (!geoCoordinate(point).isValid())
        return;
    begin();
    m_end = point;
    m_destinationSet = true;
    emit navigationTargetSelected(point, name, address);
    emit nextTargetChanged();
    if (fix.isValid()) {
        const auto coordinate = fix.coordinate();
        choosePoint({coordinate.longitude(), coordinate.latitude()});
    }
}

bool RoutePlanner::beginThrough(const QList<QPointF> &points)
{
    QList<QPointF> waypoints;
    for (const auto &point : points) {
        if (!geoCoordinate(point).isValid())
            return false;
        if (waypoints.isEmpty() || waypoints.constLast() != point)
            waypoints.append(point);
    }
    if (waypoints.size() < 2)
        return false;

    clear();
    m_start = waypoints.takeFirst();
    m_end = waypoints.takeLast();
    m_destinationSet = true;
    m_stops = std::move(waypoints);
    emit navigationTargetSelected(m_end);
    for (const auto &stop : std::as_const(m_stops))
        emit navigationTargetSelected(stop);
    if (!m_stops.isEmpty()) {
        if (publicTransport())
            setProfile(QStringLiteral("car"));
        emit stopsChanged();
    }
    calculate();
    return true;
}

void RoutePlanner::changeDestination()
{
    if (m_state == Failed && !followingTrack()) {
        ++m_resultPublication;
        setState(PickDestination);
    }
}

bool RoutePlanner::quickActionPoint(const QPointF &point, int action)
{
    using namespace RouteQuickAction;
    const auto state = m_state == Idle ? RouteQuickAction::State::Idle
        : m_state == PickStart ? RouteQuickAction::State::PickStart
        : m_state == PickDestination ? RouteQuickAction::State::PickDestination
                                   : RouteQuickAction::State::Other;
    const Snapshot snapshot{state, geoCoordinate(point).isValid(), m_arrivalPending,
                            followingTrack(), m_destinationSet, !m_route.points.isEmpty(),
                            m_calculation.busy(), m_guiding, m_guidancePaused, m_progressSession.latestFix().isValid(),
                            publicTransport(), m_end,
                            m_route.points.isEmpty() ? QPointF{} : m_route.points.constLast(), stops()};
    const auto decision = RouteQuickAction::point(snapshot, point, action);
    if (decision.promoteTrackEnd) {
        m_end = m_route.points.constLast();
        m_destinationSet = true;
    }
    if (decision.operation == Operation::Reject)
        return false;
    ++m_resultPublication;
    const auto insertTarget = [&] {
        if (action == 2) {
            m_stops.append(m_end);
            m_end = point;
        } else {
            m_stops.prepend(point);
        }
    };
    if (decision.operation == Operation::Retarget) {
        const auto remaining = stops();
        m_stops = remaining;
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        if (action == 0) {
            m_start = point;
            if (followingTrack()) {
                m_trackApproach.restartFrom(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            }
        } else {
            m_start = {m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()};
            if (followingTrack())
                m_trackApproach.replaceStart(m_progressSession.latestFix());
            if (action == 1)
                m_end = point;
            else
                insertTarget();
        }
        emit stopsChanged();
        emit nextTargetChanged();
        if (action != 0)
            emit navigationTargetSelected(point);
        saveNavigation();
        m_guidanceCalculation.retarget(m_guidancePaused);
        calculate();
        return true;
    }
    if (decision.operation == Operation::BeginFrom || decision.operation == Operation::SetStart) {
        if (decision.operation == Operation::BeginFrom) {
            beginFrom(point);
        } else {
            m_start = point;
            if (followingTrack())
                m_trackApproach.replaceStart(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            if (m_destinationSet)
                calculate();
            else
                setState(PickDestination);
        }
        return true;
    }
    if (decision.operation == Operation::ChooseDestination) {
        choosePoint(point);
        emit nextTargetChanged();
        return true;
    }
    if (decision.operation == Operation::ReplaceDestination) {
        m_end = point;
        emit navigationTargetSelected(point);
        emit nextTargetChanged();
        if (m_state != PickStart)
            calculate();
        return true;
    }
    if (decision.operation == Operation::InsertBeforeStart) {
        insertTarget();
        emit stopsChanged();
        emit nextTargetChanged();
        emit navigationTargetSelected(point);
        return true;
    }
    if (decision.operation == Operation::InsertTrackOrTransit) {
        insertTarget();
        emit stopsChanged();
        emit navigationTargetSelected(point);
        calculate();
        return true;
    }
    return insertStop(point, action == 2 ? 2 : 0);
}

bool RoutePlanner::quickActionRemoveNext()
{
    const auto decision = RouteQuickAction::removeNext(
        m_state == Ready, hasDestination(), m_guiding, m_guidancePaused,
        m_progressSession.latestFix().isValid(), m_calculation.busy(), m_passedStops, m_stops.size());
    if (decision.operation == RouteQuickAction::Removal::Reject)
        return false;
    ++m_resultPublication;
    if (decision.operation == RouteQuickAction::Removal::Arrive) {
        if (m_guiding)
            pauseGuidance();
        setArrivalPending(true);
        return true;
    }
    m_stops.removeAt(decision.index);
    emit stopsChanged();
    if (m_guiding || m_guidancePaused) {
        m_stops = stops();
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        m_start = {m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()};
        if (followingTrack())
            m_trackApproach.replaceStart(m_progressSession.latestFix());
        saveNavigation();
        m_guidanceCalculation.retarget(m_guidancePaused);
    }
    calculate();
    return true;
}

bool RoutePlanner::applyStopEdit()
{
    const auto snapshot = stopEditSnapshot();
    if (!m_stopEdit.active() || m_guiding || m_guidancePaused || followingTrack() || publicTransport()
        || !m_stopEdit.matches(snapshot))
        return false;
    const auto delta = m_stopEdit.delta(snapshot);
    if (delta.changed())
        ++m_resultPublication;
    if (delta.changed()) {
        m_stops = delta.stops;
        m_end = delta.end;
        if (delta.startChanged)
            m_start = *delta.start;
    }
    cancelStopEdit();
    for (const auto &[point, name, address] : delta.selectedTargets)
        emit navigationTargetSelected(point, name, address);
    if (delta.changed()) {
        if (delta.stopsDiffer)
            emit stopsChanged();
        if (delta.endChanged)
            emit nextTargetChanged();
        if (delta.startChanged || (m_state != PickStart && m_state != PickDestination))
            calculate();
    }
    return true;
}

bool RoutePlanner::replaceDraftEndpoint(const QPointF &point, bool start, const QString &name, bool address)
{
    if (!m_stopEdit.active() || !m_stopEdit.destinationSet() || m_guiding || m_guidancePaused
        || followingTrack() || publicTransport() || !geoCoordinate(point).isValid())
        return false;
    m_stopEdit.replaceEndpoint(point, start, name, address);
    emit draftEndpointsChanged();
    return true;
}

QGeoCoordinate RoutePlanner::draftStart() const
{
    return m_stopEdit.start() ? geoCoordinate(*m_stopEdit.start()) : QGeoCoordinate{};
}

QGeoCoordinate RoutePlanner::draftDestination() const
{
    return m_stopEdit.active() && m_stopEdit.destinationSet()
        ? geoCoordinate(m_stopEdit.end()) : QGeoCoordinate{};
}

void RoutePlanner::clear()
{
    ++m_resultPublication;
    if (m_stopEdit.active())
        cancelStopEdit();
    stopGuidance();
    m_calculation.cancelPendingAndDiscard();
    m_destinationSet = false;
    m_waitingForLinkedRouteFix = false;
    if (followingTrack()) {
        m_track = {};
        m_trackFile.clear();
        m_trackApproach.clear();
        emit trackSelectionChanged();
        emit trackChanged();
    }
    if (!m_stops.isEmpty()) {
        m_stops.clear();
        emit stopsChanged();
    }
    m_route = {};
    m_alarmIndex = {};
    setState(Idle);
    emit routeChanged();
    emit nextTargetChanged();
}

void RoutePlanner::reverse()
{
    if (m_state != Ready || m_guiding || m_guidancePaused)
        return;
    ++m_resultPublication;
    if (followingTrack()) {
        if (m_destinationSet) {
            const auto destination = TrackReverseDestination::replacement(m_track, m_end);
            if (destination) {
                m_end = *destination;
                emit nextTargetChanged();
            }
        }
        m_track.reverse = !m_track.reverse;
        emit trackChanged();
        calculate();
        return;
    }
    qSwap(m_start, m_end);
    if (m_stops.size() > 1) {
        std::reverse(m_stops.begin(), m_stops.end());
        emit stopsChanged();
    }
    emit nextTargetChanged();
    calculate();
}

void RoutePlanner::calculate()
{
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    m_arrivalRecalculation.invalidatePublication();
    const bool stop = !m_guidanceCalculation.resuming();
    if (stop)
        stopGuidance();
    const auto expected = publication + (stop ? 1 : 0);
    const auto current = [&] { return alive && alive->m_resultPublication == expected; };
    if (!current())
        return;
    if (m_guidanceCalculation.quickAction() && !m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
        if (!current())
            return;
    }
    m_route = {};
    m_alarmIndex = {};
    m_routeChoices.clear();
    setState(Calculating);
    if (!current())
        return;
    emit routeChanged();
    if (!current())
        return;
    startCalculation(m_start, true);
}

void RoutePlanner::startCalculation(const QPointF &start, bool replacementRequest)
{
    const auto factory = [this, start] {
        auto options = optionsForProfile(m_profile);
        m_reroute.captureRequest(m_passedStops);
        if (followingTrack()) {
            const auto approach = m_trackApproach.approach(m_progressSession.latestFix(), m_reroute.active(),
                                                            m_guidanceCalculation.resuming(),
                                                            m_trackFromBeginning, m_trackRouteConnections);
            if (m_destinationSet)
                return QtConcurrent::run(RouteProvider::followTrackWithTargets, m_track, m_maps, m_profile,
                                         approach, std::move(options), m_end,
                                         m_stops.sliced(m_reroute.requestedStops()));
            return QtConcurrent::run(RouteProvider::followTrack, m_track, m_maps, m_profile,
                                     approach, std::move(options));
        }
        auto stops = publicTransport() ? QList<QPointF>() : m_stops.sliced(m_reroute.requestedStops());
        auto walkingOptions = publicTransport() ? optionsForProfile(QStringLiteral("pedestrian")) : RouteProvider::Options();
        return QtConcurrent::run(RouteProvider::calculate, m_maps, start, m_end, m_profile,
                                 std::move(stops), std::move(options), std::move(walkingOptions));
    };
    if (replacementRequest)
        m_calculation.request(factory);
    else
        m_calculation.start(factory);
}

void RoutePlanner::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}
