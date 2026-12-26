#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>

#include "RoutePlanner.h"
#include "settings/ApplicationProfiles.h"
#include "quick-actions/RouteQuickAction.h"
#include "options/NavigationDisplayPreferences.h"
#include "options/RecalculationPreferences.h"
#include "calculation/RerouteDirectionPolicy.h"
#include "presentation/RouteDisplayPositionPolicy.h"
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

using PlannerSignal = void (RoutePlanner::*)();

template <typename Current>
bool notifySettings(RoutePlanner &planner, const Current &current, std::initializer_list<PlannerSignal> changes)
{
    for (auto signal : changes) {
        (planner.*signal)();
        if (!current())
            return false;
    }
    return true;
}

const std::initializer_list<PlannerSignal> profileSettings{
    &RoutePlanner::autoFollowDelayChanged, &RoutePlanner::routingOptionsChanged,
    &RoutePlanner::avoidedRoadsChanged, &RoutePlanner::voiceMutedChanged,
    &RoutePlanner::voiceProviderChanged, &RoutePlanner::voiceProvidersChanged,
    &RoutePlanner::speakStreetNamesChanged, &RoutePlanner::speakExitNumbersChanged,
    &RoutePlanner::turnByTurnDirectionsChanged, &RoutePlanner::keepInformingChanged,
    &RoutePlanner::speakGpsStatusChanged};

}

RoutePlanner::RoutePlanner(QObject *parent) : QObject(parent),
    m_recalculationPreferences(std::make_unique<RecalculationPreferences>()),
    m_displayPreferences(std::make_unique<NavigationDisplayPreferences>()),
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
    connect(&m_calculation, &RouteCalculationScheduler::replacementRequested, this,
            [this] { calculate(Reset::Replan); });
    connect(&m_calculation, &RouteCalculationScheduler::resultReady, this, [this](const RouteProvider::Route &result) {
        auto arrival = m_arrivalRecalculation.complete(!result.error.isEmpty());
        if (arrival.outcome == ArrivalRecalculation::Outcome::Rollback) {
            auto previous = std::move(*arrival.previous);
            m_route = std::move(previous.route);
            m_routeAlternatives.restore(std::move(previous.alternatives));
            const bool stopsChangedDuringRecalculation = restoreDeparture(previous.start, std::move(previous.stops));
            m_trackFollowing.approachState().replaceStart(previous.trackStart);
            m_guidanceCalculation.rollbackArrival();
            m_arrivalRecalculation.setError(result.error);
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
        m_routeAlternatives.install(m_route);
        m_transitIndex = 0;
        m_progressSession.installFullRoute();
        const auto publication = ++m_resultPublication;
        const QPointer<RoutePlanner> alive(this);
        const auto current = [&] { return alive && alive->m_resultPublication == publication; };
        if (m_recovery.restoring() && !recoveryCurrent(m_recovery.attempt()))
            return;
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
            if (m_recovery.restoring() && !recoveryCurrent(m_recovery.attempt()))
                return;
            const auto guidance = std::exchange(m_guidanceCalculation, NavigationRecovery::GuidanceCalculation{});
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
    const QPointer<RoutePlanner> alive(this);
    if (m_applicationProfiles == profiles)
        return;
    if (m_applicationProfiles)
        disconnect(m_applicationProfiles, nullptr, this, nullptr);
    m_applicationProfiles = profiles;
    if (profiles)
        connect(profiles, &ApplicationProfiles::unitsChanged, this, &RoutePlanner::refreshUnits);
    if (profiles) {
        connect(profiles, &ApplicationProfiles::availabilityChanged, this, [this, alive] {
            reconcileApplicationRoutingProfile(m_profileTransaction.selected());
            if (alive)
                emit applicationProfilesChanged();
        });
        reconcileApplicationRoutingProfile(m_settings
            ? m_settings->value(QStringLiteral("routing/selectedApplicationProfile")).toString()
            : m_profileTransaction.selected());
    } else if (!m_profileTransaction.selected().isEmpty()) {
        const auto selection = m_profileTransaction.clearSelection(m_settings, false);
        if (m_recovery.assessing()) {
            const QPointer<RoutePlanner> guard(this);
            interruptRecovery();
            if (!guard)
                return;
        }
        if (m_profileTransaction.selectionCurrent(selection) && m_profileTransaction.selectionNeedsNotification())
            publishSelection();
    }
    if (alive && m_applicationProfiles == profiles)
        emit applicationProfilesChanged();
    if (alive && m_applicationProfiles == profiles)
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
    return NavigationPresentation::guidanceText(
        progress, m_reroute.active(), m_profileTransaction.router() == RouteProvider::aircraftProfile,
        m_applicationProfiles ? m_applicationProfiles->distanceUnit() : UnitFormatter::KilometersMeters);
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
    return m_profileTransaction.router();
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
            // Availability and settings notifications can repeat the current
            // choice without expressing a new user decision.
            if (choice->id == m_profileTransaction.selected() && choice->routingProfile == m_profileTransaction.router()) {
                m_profileTransaction.persistSelection(m_settings);
                return;
            }
            setSelectedApplicationProfile(choice->id);
            return;
        }
    }
    if (!m_profileTransaction.selected().isEmpty()) {
        const auto selection = m_profileTransaction.clearSelection(m_settings, true);
        if (m_recovery.assessing()) {
            const QPointer<RoutePlanner> guard(this);
            interruptRecovery();
            if (!guard)
                return;
        }
        if (m_profileTransaction.selectionCurrent(selection) && m_profileTransaction.selectionNeedsNotification())
            publishSelection();
    }
}

void RoutePlanner::publishSelection()
{
    m_profileTransaction.selectionPublished();
    emit selectedApplicationProfileChanged();
}

void RoutePlanner::setSelectedApplicationProfile(const QString &id)
{
    for (const auto &choice : ApplicationRoutingSelection::supported(m_applicationProfiles)) {
        if (choice.id != id)
            continue;
        if (followingTrack() && choice.routingProfile == RouteProvider::transitProfile)
            return;
        applyProfile(choice.routingProfile, false, choice.id);
        return;
    }
}

void RoutePlanner::setProfile(const QString &profile)
{
    applyProfile(profile, false);
}

void RoutePlanner::applyProfile(const QString &profile, bool restoring, const QString &applicationId)
{
    if (!RouteProvider::supportsProfile(profile)
        || (followingTrack() && profile == RouteProvider::transitProfile))
        return;
    const QPointer<RoutePlanner> alive(this);
    const auto revision = m_profileTransaction.beginRequest();
    const auto installation = m_recovery.installation();
    const bool interrupting = !restoring && m_recovery.assessing();
    if (interrupting) {
        // Even a confirmation interrupts recovery. Keep the old selection
        // intact until observers have had a chance to take over the route.
        const auto stored = m_profileTransaction.preference(m_settings);
        if (!interruptRecovery() || !alive || !m_profileTransaction.requestCurrent(revision)
            || installation != m_recovery.installation() || stored != m_profileTransaction.preference(m_settings))
            return;
    }
    const bool selecting = !applicationId.isEmpty();
    const auto matching = m_profileTransaction.matching(m_applicationProfiles, profile, applicationId);
    if (selecting && matching != applicationId)
        return; // Choice removed or remapped by an interruption observer.
    const bool changed = matching != m_profileTransaction.selected();
    const bool routerChanged = m_profileTransaction.router() != profile;
    if (!changed && !routerChanged && !selecting)
        return;
    // A confirmation can supersede an uncommitted request. Once committed,
    // the ID notification and router recalculation belong to the fields that
    // changed. A same-router alias replaces only the ID notification.
    const auto publication = m_resultPublication;
    const auto selection = m_profileTransaction.select(matching, selecting, revision, m_settings);
    // Preserve the established direct setter's selected-before-router order.
    // During recovery both fields must be committed before any observer runs.
    const bool deferSelection = selecting || restoring || interrupting;
    if (changed && !deferSelection) {
        const auto written = m_profileTransaction.preference(m_settings);
        publishSelection();
        if (!alive || installation != m_recovery.installation())
            return;
        const auto settlement = m_profileTransaction.settleProvisional(selection, profile, written,
                                                   publication != m_resultPublication, m_settings);
        if (settlement == RoutingProfileTransaction::Settlement::Superseded)
            return;
        if (settlement == RoutingProfileTransaction::Settlement::Withdrawn) {
            // The replacement started on the old router. Withdraw only this
            // provisional selection, leaving an independent settings edit intact.
            publishSelection();
            return;
        }
    }
    if (routerChanged) {
        m_avoidedRoads.discardLookup();
        const auto router = m_profileTransaction.commitRouter(profile);
        const auto ownsRouter = [&] {
            return alive && router == m_profileTransaction.routerRevision() && (!restoring || m_recovery.restoring());
        };
        const auto current = [&] {
            return ownsRouter() && installation == m_recovery.installation();
        };
        if (notifySettings(*this, current, {&RoutePlanner::profileChanged, &RoutePlanner::autoZoomScaleChanged})
            && notifySettings(*this, current, profileSettings)) {
            m_announcements.resetSpeedWarning();
            notifySettings(*this, current, {
                    &RoutePlanner::spokenWarningsChanged, &RoutePlanner::speedLimitToleranceChanged,
                    &RoutePlanner::showArrivalTimeChanged, &RoutePlanner::showIntermediateArrivalTimeChanged,
                    &RoutePlanner::arrivalDistanceChanged, &RoutePlanner::snapToRoadChanged,
                    &RoutePlanner::alwaysShowSpeedLimitChanged, &RoutePlanner::canAvoidRoadChanged});
        }
        // A reload publishes its own settings. It does not recalculate a live
        // route when it confirms the router just committed by this call.
        if (ownsRouter() && publication == m_resultPublication
            && (m_state == Ready || m_state == Calculating || m_state == Failed))
            calculate(Reset::Replan);
    }
    // Ordinary application selection has a final notification of the live ID
    // even after a nested selection. A superseded restore owns no such signal.
    if (changed && deferSelection && alive && installation == m_recovery.installation()
        && (m_profileTransaction.selectionCurrent(selection.revision) || (!restoring && !interrupting)))
        publishSelection();
}

QVariantList RoutePlanner::routeAlternatives() const
{
    QVariantList choices;
    for (const auto &route : m_routeAlternatives.choices())
        choices.append(QVariantMap{{QStringLiteral("label"), tr("%1 km · %2").arg(
            QLocale().toString(route.distance / 1000, 'f', 1),
            RoutePresentation::formatDuration(route.duration))}});
    return choices;
}

void RoutePlanner::setRouteAlternativeIndex(int index)
{
    if (!m_routeAlternatives.select(index, !m_guiding && !m_guidancePaused && m_state == Ready, m_route))
        return;
    ++m_resultPublication;
    emit routeChanged();
}

bool RoutePlanner::snapToRoad() const
{
    return m_displayPreferences->snapToRoad(m_profileTransaction.router());
}

void RoutePlanner::setSnapToRoad(bool enabled)
{
    if (m_displayPreferences->setSnapToRoad(m_profileTransaction.router(), enabled, m_settings))
        emit snapToRoadChanged();
}

QGeoPositionInfo RoutePlanner::displayPosition(const QGeoPositionInfo &fix, bool *snapped) const
{
    if (snapped)
        *snapped = false;
    const auto *progress = progressForFix(fix);
    if (!snapToRoad() || !progress || progress->offRoute || m_reroute.active())
        return fix;
    const auto result = RouteDisplayPositionPolicy::snappedPosition(fix, m_route,
                                                                     progress->matchedEdge, fastProfile());
    if (!result)
        return fix;
    if (snapped)
        *snapped = true;
    return *result;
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
                                               RouteProvider::profileSpeed(m_profileTransaction.router()));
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
    return m_displayPreferences->showArrivalTime(m_profileTransaction.router());
}

RoutePlanner::ArrivalDistance RoutePlanner::arrivalDistance() const
{
    return ArrivalDistance(m_displayPreferences->arrivalDistance(m_profileTransaction.router(), autoFollowProfile()));
}

void RoutePlanner::setArrivalDistance(ArrivalDistance choice)
{
    if (m_displayPreferences->setArrivalDistance(m_profileTransaction.router(), autoFollowProfile(), int(choice), m_settings))
        emit arrivalDistanceChanged();
}


void RoutePlanner::setShowArrivalTime(bool show)
{
    if (m_displayPreferences->setShowArrivalTime(m_profileTransaction.router(), show, m_settings))
        emit showArrivalTimeChanged();
}

bool RoutePlanner::showIntermediateArrivalTime() const
{
    return m_displayPreferences->showIntermediateArrivalTime(m_profileTransaction.router());
}

void RoutePlanner::setShowIntermediateArrivalTime(bool show)
{
    if (m_displayPreferences->setShowIntermediateArrivalTime(m_profileTransaction.router(), show, m_settings))
        emit showIntermediateArrivalTimeChanged();
}

void RoutePlanner::setVoiceProvider(const QString &provider)
{
    if (!m_voicePreferences.acceptsProvider(provider, m_profileTransaction.router(), autoFollowProfile()))
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voicePreferences.setProvider(autoFollowProfile(), provider, m_settings);
    emit stopSpeaking();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
}

void RoutePlanner::setAvailableVoiceEngines(const QStringList &engines)
{
    if (m_voicePreferences.setAvailableEngines(engines))
        emit voiceProvidersChanged();
}

QVariantList RoutePlanner::voiceProviders() const
{
    return m_voicePreferences.providers(m_profileTransaction.router(), autoFollowProfile());
}

double RoutePlanner::speedLimitTolerance() const
{
    return m_displayPreferences->speedLimitTolerance(m_profileTransaction.router(), autoFollowProfile());
}

double RoutePlanner::minimumSpeedLimitTolerance() const
{
    return std::max(-10.0, -RouteProvider::profileSpeed(m_profileTransaction.router()) * 1.8);
}

double RoutePlanner::maximumSpeedLimitTolerance() const
{
    return std::min(20.0, RouteProvider::profileSpeed(m_profileTransaction.router()) * 3.6);
}

void RoutePlanner::setSpeedLimitTolerance(double value)
{
    if (m_displayPreferences->setSpeedLimitTolerance(m_profileTransaction.router(), autoFollowProfile(), value,
            minimumSpeedLimitTolerance(), maximumSpeedLimitTolerance(), m_settings,
            [this] { m_announcements.clearPendingSpeedWarning(); }))
        emit speedLimitToleranceChanged();
}

bool RoutePlanner::alwaysShowSpeedLimit() const
{
    return m_displayPreferences->alwaysShowSpeedLimit(m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setAlwaysShowSpeedLimit(bool always)
{
    if (m_displayPreferences->setAlwaysShowSpeedLimit(m_profileTransaction.router(), autoFollowProfile(), always, m_settings))
        emit alwaysShowSpeedLimitChanged();
}

RoutePlanner::AutoZoomScale RoutePlanner::autoZoomScale() const
{
    return AutoZoomScale(m_displayPreferences->autoZoomScale(m_profileTransaction.router()));
}

int RoutePlanner::autoFollowDelay() const
{
    return m_displayPreferences->autoFollowDelay(m_profileTransaction.router(), autoFollowProfile());
}

QString RoutePlanner::autoFollowProfile() const
{
    return m_autoFollowProfile.isEmpty() ? m_profileTransaction.router() : m_autoFollowProfile;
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
    if (m_displayPreferences->setAutoFollowDelay(m_profileTransaction.router(), autoFollowProfile(), seconds, m_settings))
        emit autoFollowDelayChanged();
}

void RoutePlanner::setAutoZoomScale(AutoZoomScale scale)
{
    if (m_displayPreferences->setAutoZoomScale(m_profileTransaction.router(), int(scale), m_settings))
        emit autoZoomScaleChanged();
}

void RoutePlanner::toggleQuickActionAutoZoom()
{
    if (m_displayPreferences->toggleAutoZoom(m_profileTransaction.router(), m_settings))
        emit autoZoomScaleChanged();
}

int RoutePlanner::manualZoomPauseMs() const
{
    return m_profileTransaction.router() == QLatin1String("car") || m_profileTransaction.router() == QLatin1String("truck")
        || m_profileTransaction.router() == QLatin1String("motorcycle") || m_profileTransaction.router() == QLatin1String("bicycle") ? 15000 : 4500;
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
    m_voicePreferences.setFlag(VoicePreferences::Muted, m_profileTransaction.router(), autoFollowProfile(), muted, m_settings);
    if (muted)
        emit stopSpeaking();
    emit voiceMutedChanged();
}

void RoutePlanner::setSettings(QSettings &settings)
{
    const QPointer<RoutePlanner> alive(this);
    const bool replacingRestore = m_recovery.restoring();
    m_settings = &settings;
    m_recovery.load(settings.contains(NavigationRecovery::activeRouteKey));
    const auto installation = m_recovery.installation();
    const auto current = [&] { return alive && installation == m_recovery.installation(); };
    if (replacingRestore) {
        resetNavigation(Reset::Restore);
        if (!current())
            return;
    }
    if (m_applicationProfiles) {
        reconcileApplicationRoutingProfile(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString());
        if (!current())
            return;
    }
    // A profileChanged observer can reinstall settings before the corresponding
    // ID notification. Deliver the reconciled ID here, once, on the new store.
    if (m_profileTransaction.selectionNeedsNotification()) {
        publishSelection();
        if (!current())
            return;
    }
    if (!replacingRestore) {
        emit resumePendingChanged();
        if (!current())
            return;
    }
    const bool trackFromBeginning =
        settings.value(QStringLiteral("routing/gpxPassWholeRoute"), false).toBool();
    const bool trackRouteConnections =
        settings.value(QStringLiteral("routing/gpxCalculateRouteParts"), true).toBool();
    const bool trackRecalculateReverse =
        settings.value(QStringLiteral("routing/gpxRecalculateReverse"), true).toBool();
    m_trackFollowing.loadPolicy(trackFromBeginning, trackRouteConnections, trackRecalculateReverse);
    loadRoutingOptions(settings);
    m_voicePreferences.load(settings);
    m_displayPreferences->load(settings);
    if (notifySettings(*this, current, profileSettings))
        notifySettings(*this, current, {
            &RoutePlanner::spokenWarningsChanged, &RoutePlanner::speedLimitToleranceChanged,
            &RoutePlanner::showArrivalTimeChanged, &RoutePlanner::showIntermediateArrivalTimeChanged,
            &RoutePlanner::alwaysShowSpeedLimitChanged, &RoutePlanner::autoZoomScaleChanged,
            &RoutePlanner::arrivalDistanceChanged, &RoutePlanner::snapToRoadChanged,
            &RoutePlanner::trackFromBeginningChanged, &RoutePlanner::trackRouteConnectionsChanged,
            &RoutePlanner::trackReverseStrategyChanged});
}

QList<QPointF> RoutePlanner::stops() const
{
    return m_progressSession.remainingStops(allStops(), m_guiding || m_guidancePaused);
}

QList<QPointF> RoutePlanner::navigationTargets() const
{
    return itinerary(stops());
}

const RouteProgress::Update *RoutePlanner::progressForFix(const QGeoPositionInfo &fix) const
{
    return m_guiding && m_progressSession.progressFix() == fix && m_progressSession.latest().matchedEdge >= 0
        ? &m_progressSession.latest() : nullptr;
}

QGeoCoordinate RoutePlanner::nextTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_progressSession.passed() : 0;
    if (nextStop < allStops().size())
        return nextExplicitTarget(nextStop);
    return accessibilityDestination();
}

QGeoCoordinate RoutePlanner::bearingTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_progressSession.passed() : 0;
    return nextExplicitTarget(nextStop);
}

QGeoCoordinate RoutePlanner::routeStart() const
{
    if (!destinationSet() || m_state == Idle || m_state == PickStart || followingTrack())
        return {};
    return geoCoordinate(start());
}

QGeoCoordinate RoutePlanner::accessibilityDestination() const
{
    if (destinationSet())
        return geoCoordinate(end());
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
    return m_trackFollowing.active();
}

bool RoutePlanner::trackUsesRoutePoints() const
{
    return m_trackFollowing.usesRoutePoints();
}

bool RoutePlanner::trackHasSavedRoute() const
{
    return m_trackFollowing.hasSavedRoute();
}

void RoutePlanner::setTrackRecalculateReverse(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackFollowing.recalculateReverse() == enabled)
        return;
    m_trackFollowing.setRecalculateReverse(enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/gpxRecalculateReverse"), enabled);
    emit trackReverseStrategyChanged();
    if (followingTrack() && m_trackFollowing.reverse() && trackHasSavedRoute())
        calculate();
}

void RoutePlanner::setTrackConnectRoutePointsStraight(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackFollowing.connectRoutePointsStraight() == enabled)
        return;
    m_trackFollowing.setConnectRoutePointsStraight(enabled);
    emit trackConnectRoutePointsStraightChanged();
    if (followingTrack())
        calculate();
}

void RoutePlanner::setTrackFromBeginning(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackFollowing.fromBeginning() == enabled)
        return;
    m_trackFollowing.setFromBeginning(enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/gpxPassWholeRoute"), enabled);
    emit trackFromBeginningChanged();
    if (followingTrack())
        calculate();
}

void RoutePlanner::setTrackRouteConnections(bool enabled)
{
    if (m_guiding || m_guidancePaused || m_trackFollowing.routeConnections() == enabled)
        return;
    m_trackFollowing.setRouteConnections(enabled);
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
    m_progressSession.initialize(m_route, allStops());
    m_trackFollowing.approachState().checkpoint(m_route.distance);
    m_announcements.reset();
    m_announcements.resetSpeedWarning();
    m_announcements.resetRecalculation();
    resetRouteWarnings();
    m_deviationRepeatAfter = 0;
    emit stopSpeaking();
    if (!current())
        return;
    if (m_recovery.restoring()) {
        if (!recoveryCurrent(m_recovery.attempt()))
            return;
        m_recovery.finish();
    }
    m_progressSession.beginGuidance();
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
    if (!m_guiding || arrivalPending())
        return;
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_guiding = false;
    m_guidancePaused = true;
    m_guidanceCalculation.pause();
    m_reroute.cancel(m_calculation);
    if (!m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
        if (!current())
            return;
    }
    m_guidance = tr("Navigation paused");
    emit stopSpeaking();
    if (!current())
        return;
    saveNavigation();
    if (!current())
        return;
    emit guidanceChanged();
}

void RoutePlanner::setArrivalPending(bool pending)
{
    if (!m_arrivalRecalculation.setPending(pending))
        return;
    emit arrivalPendingChanged();
}

void RoutePlanner::finishArrival()
{
    if (arrivalPending())
        clear();
}

void RoutePlanner::continueAfterArrival()
{
    if (m_arrivalRecalculation.dismiss())
        emit arrivalPendingChanged();
}

void RoutePlanner::recalculateAfterArrival()
{
    if (!m_arrivalRecalculation.begin(destinationSet() || followingTrack(),
                                      m_progressSession.latestFix().isValid(),
                                      {m_route, m_routeAlternatives.choices(), start(), m_trackFollowing.approachState().start(), allStops()}))
        return;
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    emit arrivalPendingChanged();
    if (!current())
        return;
    if (followingTrack())
        m_trackFollowing.approachState().replaceStart(m_progressSession.latestFix());
    else
        chooseStart({m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()});
    if (m_progressSession.passed() > 0) {
        retainStops(m_progressSession.remainingStops(allStops()));
        emit stopsChanged();
        if (!current())
            return;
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
    return followTrack({tracks ? tracks->document(row) : nullptr, segment, route}, fix,
                       tracks ? tracks->fileName(row) : QString());
}

QList<RouteProximity::Place> RoutePlanner::trackWaypoints() const
{
    QList<RouteProximity::Place> result;
    if (!m_trackFollowing.selection().document)
        return result;
    for (qsizetype i = 0; i < m_trackFollowing.selection().document->points.size(); ++i) {
        const auto &point = m_trackFollowing.selection().document->points.at(i);
        const auto &position = point->position;
        if (QGeoCoordinate(position.latitude, position.longitude).isValid())
            result.append({point->name, point->type, {position.longitude, position.latitude}, point->description, i});
    }
    return result;
}

bool RoutePlanner::followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix)
{
    return followTrack(std::move(selection), fix, {});
}

bool RoutePlanner::followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix, const QString &file)
{
    selection.recalculateReverseRoute = m_trackFollowing.recalculateReverse();
    if (!RouteProvider::hasNavigableTrackSelection(selection))
        return false;
    if (!resetNavigation(Reset::Clear))
        return false;
    const QPointer<RoutePlanner> alive(this);
    const auto beforeProfile = m_trackFollowing.selectionRevision();
    if (publicTransport())
        setProfile(QStringLiteral("pedestrian"));
    if (!alive || alive->m_trackFollowing.selectionRevision() != beforeProfile)
        return false;
    m_trackFollowing.replace(std::move(selection), fix);
    m_trackFollowing.setFile(file);
    const auto selectionRevision = m_trackFollowing.selectionRevision();
    const auto selectionCurrent = [&] {
        return alive && alive->m_trackFollowing.selectionRevision() == selectionRevision;
    };
    emit trackSelectionChanged();
    if (!selectionCurrent())
        return true;
    emit trackChanged();
    if (!selectionCurrent())
        return true;
    emit trackConnectRoutePointsStraightChanged();
    if (selectionCurrent())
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
        m_trackFollowing.active() && m_trackFollowing.selection().document->creator != QStringLiteral("OsmAndRouterV2"), preferences);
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
    const auto publication = m_resultPublication;
    const auto calculationGeneration = m_calculation.generation();
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] {
        return alive && alive->m_resultPublication == publication
            && alive->m_guidanceGeneration == guidanceGeneration
            && alive->m_calculation.generation() == calculationGeneration;
    };
    const auto completion = m_reroute.complete(m_progressSession.passed(), m_calculation.generation());
    if (completion.obsolete) {
        // A changed target list must not inherit the obsolete request's delay.
        updatePosition(m_progressSession.latestFix());
        return;
    }
    if (route.error.isEmpty() && route.points.size() < 2)
        route.error = tr("Empty route calculated.");
    const QString failure = route.error;
    if (route.error.isEmpty() && m_reroute.requestedStops() == m_progressSession.passed()) {
        const bool againstMovement = RerouteDirectionPolicy::isAgainstMovement(route, m_progressSession.latestFix());
        if (againstMovement)
            m_reroute.againstMovement();
        m_route = std::move(route);
        m_progressSession.reroute(m_route, allStops(), m_reroute.requestedStops());
        setRouteEdge(-1);
        if (!current())
            return;
        m_announcements.reset();
        resetRouteWarnings();
        emit stopSpeaking();
        if (!current())
            return;
        emit routeCalculationSucceeded();
        if (!current())
            return;
        emit routeChanged();
        if (!current())
            return;
        m_deviationRepeatAfter = 0;
        if (m_announcements.recalculationDue(m_progressSession.latestFix().timestamp().toMSecsSinceEpoch(), againstMovement))
            announceRoute(true);
        if (!current())
            return;
    }
    updatePosition(m_progressSession.latestFix());
    if (current() && !failure.isEmpty() && m_guiding
        && m_reroute.mayReport(completion, m_progressSession.passed(), m_calculation.generation()))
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
    if (coverageRemoved && !m_recovery.pending() && m_profileTransaction.router() != RouteProvider::aircraftProfile)
        clear();
}

void RoutePlanner::choosePoint(const QPointF &point)
{
    if (!geoCoordinate(point).isValid())
        return;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    if (m_state == PickStart) {
        m_waitingForLinkedRouteFix = false;
        chooseStart(point);
        if (destinationSet())
            calculate();
        else
            setState(PickDestination);
    } else if (m_state == PickDestination) {
        ++m_destinationChoicePublication;
        chooseEnd(point);
        emit navigationTargetSelected(point);
        if (!current())
            return;
        emit nextTargetChanged();
        if (current())
            calculate();
    }
}

void RoutePlanner::begin()
{
    if (resetNavigation(Reset::Clear))
        setState(PickStart);
}

void RoutePlanner::beginFrom(const QPointF &point)
{
    if (!resetNavigation(Reset::Clear))
        return;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    setState(PickStart);
    if (alive && publication == m_resultPublication)
        choosePoint(point);
}

void RoutePlanner::beginTo(const QPointF &point, const QGeoPositionInfo &fix, const QString &name, bool address)
{
    if (!geoCoordinate(point).isValid())
        return;
    if (!resetNavigation(Reset::Clear))
        return;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    setState(PickStart);
    if (!current() || m_state != PickStart)
        return;
    chooseEnd(point);
    emit navigationTargetSelected(point, name, address);
    if (!current())
        return;
    emit nextTargetChanged();
    if (current() && fix.isValid()) {
        const auto coordinate = fix.coordinate();
        choosePoint({coordinate.longitude(), coordinate.latitude()});
    }
}

bool RoutePlanner::beginThrough(const QList<QPointF> &points)
{
    auto targets = RouteTargets::through(points);
    if (!targets)
        return false;

    if (!resetNavigation(Reset::Clear))
        return false;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    RouteTargets::operator=(std::move(*targets));
    const auto stopsToPublish = allStops();
    emit navigationTargetSelected(end());
    if (!current())
        return true;
    for (const auto &stop : stopsToPublish) {
        emit navigationTargetSelected(stop);
        if (!current())
            return true;
    }
    if (!allStops().isEmpty()) {
        const auto usesPublicTransport = publicTransport();
        if (!current())
            return true;
        if (usesPublicTransport) {
            setProfile(QStringLiteral("car"));
            if (!current())
                return true;
            // Profile or settings observers may make a nested choice while
            // the accepted target publication is idle. Continue with the
            // committed planner state unless they superseded the route.
        }
        emit stopsChanged();
        if (!current())
            return true;
    }
    if (current())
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
    const Snapshot snapshot{state, geoCoordinate(point).isValid(), arrivalPending(),
                            followingTrack(), destinationSet(), !m_route.points.isEmpty(),
                            m_calculation.busy(), m_guiding, m_guidancePaused, m_progressSession.latestFix().isValid(),
                            publicTransport(), end(),
                            m_route.points.isEmpty() ? QPointF{} : m_route.points.constLast(), stops(), allStops()};
    const auto decision = RouteQuickAction::point(snapshot, point, action);
    applyQuickAction(decision, snapshot.trackEnd);
    if (decision.operation == Operation::Reject)
        return false;
    if (decision.operation == Operation::InsertOrdinary)
        return insertStop(point, action == 2 ? 2 : 0);
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    if (decision.operation == Operation::Retarget) {
        m_progressSession.resetStops();
        if (decision.start == StartSource::Point) {
            chooseStart(point);
            if (followingTrack()) {
                m_trackFollowing.approachState().restartFrom(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            }
        } else {
            chooseStart({m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()});
            if (followingTrack())
                m_trackFollowing.approachState().replaceStart(m_progressSession.latestFix());
        }
        emit stopsChanged();
        if (!current())
            return true;
        emit nextTargetChanged();
        if (!current())
            return true;
        if (decision.start == StartSource::CurrentFix)
            emit navigationTargetSelected(point);
        if (!current())
            return true;
        saveNavigation();
        if (!current())
            return true;
        m_guidanceCalculation.retarget(m_guidancePaused);
        if (current())
            calculate();
        return true;
    }
    if (decision.operation == Operation::BeginFrom || decision.operation == Operation::SetStart) {
        if (decision.operation == Operation::BeginFrom) {
            beginFrom(point);
            if (!current())
                return true;
        } else {
            chooseStart(point);
            if (followingTrack())
                m_trackFollowing.approachState().replaceStart(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            if (destinationSet()) {
                calculate();
                if (!current())
                    return true;
            } else {
                setState(PickDestination);
            }
        }
        return true;
    }
    if (decision.operation == Operation::ChooseDestination) {
        const auto publication = m_resultPublication;
        const auto choicePublication = m_destinationChoicePublication;
        const QPointer<RoutePlanner> alive(this);
        choosePoint(point);
        // Keep the historical notification after choosePoint's calculation,
        // unless a nested callback replaced or cleared this destination.
        if (alive && alive->m_resultPublication == publication + 2
            && alive->m_destinationChoicePublication == choicePublication + 1
            && alive->destinationSet() && alive->end() == point)
            emit nextTargetChanged();
        return true;
    }
    if (decision.operation == Operation::ReplaceDestination) {
        chooseEnd(point);
        emit navigationTargetSelected(point);
        if (!current())
            return true;
        emit nextTargetChanged();
        if (current() && m_state != PickStart)
            calculate();
        return true;
    }
    if (decision.operation == Operation::InsertBeforeStart) {
        emit stopsChanged();
        if (!current())
            return true;
        emit nextTargetChanged();
        if (!current())
            return true;
        emit navigationTargetSelected(point);
        return true;
    }
    if (decision.operation == Operation::InsertTrackOrTransit) {
        emit stopsChanged();
        if (!current())
            return true;
        emit navigationTargetSelected(point);
        if (current())
            calculate();
        return true;
    }
    return false;
}

bool RoutePlanner::quickActionRemoveNext()
{
    const auto decision = RouteQuickAction::removeNext(
        m_state == Ready, hasDestination(), m_guiding, m_guidancePaused,
        m_progressSession.latestFix().isValid(), m_calculation.busy(), m_progressSession.passed(), allStops().size());
    if (decision.operation == RouteQuickAction::Removal::Reject)
        return false;
    ++m_resultPublication;
    if (decision.operation == RouteQuickAction::Removal::Arrive) {
        const QPointer<RoutePlanner> alive(this);
        const auto publication = m_resultPublication;
        const auto wasGuiding = m_guiding;
        const auto pauseChangesPublication = wasGuiding && !arrivalPending();
        if (wasGuiding)
            pauseGuidance();
        if (!alive || alive->m_resultPublication != publication + (pauseChangesPublication ? 1 : 0))
            return true;
        setArrivalPending(true);
        return true;
    }
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    removeWaypoint(decision.index);
    emit stopsChanged();
    if (!alive || alive->m_resultPublication != publication)
        return true;
    if (m_guiding || m_guidancePaused) {
        retainStops(stops());
        m_progressSession.resetStops();
        chooseStart({m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()});
        if (followingTrack())
            m_trackFollowing.approachState().replaceStart(m_progressSession.latestFix());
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
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    if (delta.changed())
        commitDraft(delta);
    m_stopEdit.clear();
    emit draftStopsChanged();
    if (!current())
        return true;
    emit draftEndpointsChanged();
    if (!current())
        return true;
    for (const auto &[point, name, address] : delta.selectedTargets) {
        emit navigationTargetSelected(point, name, address);
        if (!current())
            return true;
    }
    if (delta.changed()) {
        if (delta.stopsDiffer) {
            emit stopsChanged();
            if (!current())
                return true;
        }
        if (delta.endChanged) {
            emit nextTargetChanged();
            if (!current())
                return true;
        }
        if (delta.startChanged || (m_state != PickStart && m_state != PickDestination))
            calculate();
    }
    return true;
}

bool RoutePlanner::replaceDraftEndpoint(const QPointF &point, bool start, const QString &name, bool address)
{
    if (m_guiding || m_guidancePaused || followingTrack() || publicTransport())
        return false;
    if (!m_stopEdit.replaceEndpoint(point, start, name, address))
        return false;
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

void RoutePlanner::reverse()
{
    if (m_state != Ready || m_guiding || m_guidancePaused)
        return;
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    if (followingTrack()) {
        if (destinationSet()) {
            const auto destination = TrackReverseDestination::replacement(m_trackFollowing.selection(), end());
            if (destination) {
                chooseEnd(*destination);
                emit nextTargetChanged();
                if (!current())
                    return;
            }
        }
        m_trackFollowing.toggleReverse();
        emit trackChanged();
        if (current())
            calculate();
        return;
    }
    if (reverseItinerary()) {
        emit stopsChanged();
        if (!current())
            return;
    }
    emit nextTargetChanged();
    if (current())
        calculate();
}

void RoutePlanner::calculate(Reset mode)
{
    m_arrivalRecalculation.invalidatePublication();
    if (!m_guidanceCalculation.resuming() && !resetNavigation(mode))
        return;
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    if (m_guidanceCalculation.quickAction() && !m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
        if (!current())
            return;
    }
    m_route = {};
    m_alarmGuidance.clearIndex();
    m_routeAlternatives.clear();
    setState(Calculating);
    if (!current())
        return;
    emit routeChanged();
    if (!current())
        return;
    if (!m_recovery.restoring() || recoveryCurrent(m_recovery.attempt()))
        startCalculation(start(), true);
}

void RoutePlanner::startCalculation(const QPointF &start, bool replacementRequest)
{
    const auto factory = [this, start] {
        auto options = optionsForProfile(m_profileTransaction.router());
        m_reroute.captureRequest(m_progressSession.passed());
        if (followingTrack()) {
            const auto request = m_trackFollowing.calculationRequest(
                m_progressSession.latestFix(), m_reroute.active(), m_guidanceCalculation.resuming());
            if (destinationSet())
                return QtConcurrent::run(RouteProvider::followTrackWithTargets, request.selection, m_maps, m_profileTransaction.router(),
                                         request.approach, std::move(options), end(),
                                         allStops().sliced(m_reroute.requestedStops()));
            return QtConcurrent::run(RouteProvider::followTrack, request.selection, m_maps, m_profileTransaction.router(),
                                     request.approach, std::move(options));
        }
        auto stops = publicTransport() ? QList<QPointF>() : allStops().sliced(m_reroute.requestedStops());
        auto walkingOptions = publicTransport() ? optionsForProfile(QStringLiteral("pedestrian")) : RouteProvider::Options();
        return QtConcurrent::run(RouteProvider::calculate, m_maps, start, end(), m_profileTransaction.router(),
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
