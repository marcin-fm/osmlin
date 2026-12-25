#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>

#include "RoutePlanner.h"
#include "settings/ApplicationProfiles.h"
#include "quick-actions/RouteQuickAction.h"
#include "options/NavigationDisplayPreferences.h"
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

// A present invalid QVariant is distinct from a missing preference.
std::optional<QVariant> selectedPreference(const QSettings *settings)
{
    const auto key = QStringLiteral("routing/selectedApplicationProfile");
    if (settings && settings->contains(key))
        return settings->value(key);
    return std::nullopt;
}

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
    connect(&m_calculation, &RouteCalculationScheduler::replacementRequested, this,
            [this] { calculate(Reset::Replan); });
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
        m_routeChoices.clear();
        m_routeAlternativeIndex = 0;
        if (m_route.error.isEmpty() && !m_route.alternatives.isEmpty()) {
            auto alternatives = std::move(m_route.alternatives);
            m_routeChoices.append(m_route);
            m_routeChoices.append(alternatives);
        }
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
            reconcileApplicationRoutingProfile(m_selectedApplicationProfile);
            if (alive)
                emit applicationProfilesChanged();
        });
        reconcileApplicationRoutingProfile(m_settings
            ? m_settings->value(QStringLiteral("routing/selectedApplicationProfile")).toString()
            : m_selectedApplicationProfile);
    } else if (!m_selectedApplicationProfile.isEmpty()) {
        ++m_profileRevision;
        const auto selection = ++m_selectionRevision;
        m_selectedApplicationProfile.clear();
        if (m_recovery.assessing()) {
            const QPointer<RoutePlanner> guard(this);
            interruptRecovery();
            if (!guard)
                return;
        }
        if (selection == m_selectionRevision && m_notifiedSelection != selection)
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
        progress, m_reroute.active(), m_profile == RouteProvider::aircraftProfile,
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
            // Availability and settings notifications can repeat the current
            // choice without expressing a new user decision.
            if (choice->id == m_selectedApplicationProfile && choice->routingProfile == m_profile) {
                if (m_settings)
                    m_settings->setValue(QStringLiteral("routing/selectedApplicationProfile"), choice->id);
                return;
            }
            setSelectedApplicationProfile(choice->id);
            return;
        }
    }
    if (!m_selectedApplicationProfile.isEmpty()) {
        ++m_profileRevision;
        const auto selection = ++m_selectionRevision;
        m_selectedApplicationProfile.clear();
        if (m_settings)
            m_settings->remove(QStringLiteral("routing/selectedApplicationProfile"));
        if (m_recovery.assessing()) {
            const QPointer<RoutePlanner> guard(this);
            interruptRecovery();
            if (!guard)
                return;
        }
        if (selection == m_selectionRevision && m_notifiedSelection != selection)
            publishSelection();
    }
}

void RoutePlanner::publishSelection()
{
    m_notifiedSelection = m_selectionRevision;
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
    const auto revision = ++m_profileRevision;
    const auto installation = m_recovery.installation();
    const auto key = QStringLiteral("routing/selectedApplicationProfile");
    const bool interrupting = !restoring && m_recovery.assessing();
    if (interrupting) {
        // Even a confirmation interrupts recovery. Keep the old selection
        // intact until observers have had a chance to take over the route.
        const auto stored = selectedPreference(m_settings);
        if (!interruptRecovery() || !alive || revision != m_profileRevision
            || installation != m_recovery.installation() || stored != selectedPreference(m_settings))
            return;
    }
    const bool selecting = !applicationId.isEmpty();
    const auto matching = m_applicationProfiles ? ApplicationRoutingSelection::matching(
        ApplicationRoutingSelection::supported(m_applicationProfiles), profile,
        selecting ? applicationId : m_selectedApplicationProfile, m_applicationProfiles->active())
        : QString();
    if (selecting && matching != applicationId)
        return; // Choice removed or remapped by an interruption observer.
    const bool changed = matching != m_selectedApplicationProfile;
    const bool routerChanged = m_profile != profile;
    if (!changed && !routerChanged && !selecting)
        return;
    // A confirmation can supersede an uncommitted request. Once committed,
    // the ID notification and router recalculation belong to the fields that
    // changed. A same-router alias replaces only the ID notification.
    const auto selection = changed ? ++m_selectionRevision : m_selectionRevision;
    const auto publication = m_resultPublication;
    const auto previousId = m_selectedApplicationProfile;
    const auto previousPreference = selectedPreference(m_settings);
    m_selectedApplicationProfile = matching;
    if (m_settings && (changed || selecting)) {
        if (matching.isEmpty())
            m_settings->remove(key);
        else
            m_settings->setValue(key, matching);
    }
    // Preserve the established direct setter's selected-before-router order.
    // During recovery both fields must be committed before any observer runs.
    const bool deferSelection = selecting || restoring || interrupting;
    if (changed && !deferSelection) {
        const auto written = selectedPreference(m_settings);
        publishSelection();
        if (!alive || installation != m_recovery.installation() || selection != m_selectionRevision)
            return;
        if (revision != m_profileRevision && m_profile == profile)
            return; // A nested call already committed the requested router.
        const bool stillWritten = written == selectedPreference(m_settings);
        if (publication != m_resultPublication || !stillWritten || revision != m_profileRevision) {
            // The replacement started on the old router. Withdraw only this
            // provisional selection, leaving an independent settings edit intact.
            ++m_profileRevision;
            ++m_selectionRevision;
            m_selectedApplicationProfile = previousId;
            if (m_settings && stillWritten) {
                if (previousPreference)
                    m_settings->setValue(key, *previousPreference);
                else
                    m_settings->remove(key);
            }
            publishSelection();
            return;
        }
    }
    if (routerChanged) {
        const auto router = ++m_routerRevision;
        const auto ownsRouter = [&] {
            return alive && router == m_routerRevision && (!restoring || m_recovery.restoring());
        };
        const auto current = [&] {
            return ownsRouter() && installation == m_recovery.installation();
        };
        m_avoidedRoads.discardLookup();
        m_profile = profile;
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
        && (selection == m_selectionRevision || (!restoring && !interrupting)))
        publishSelection();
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
    if (m_notifiedSelection != m_selectionRevision) {
        publishSelection();
        if (!current())
            return;
    }
    if (!replacingRestore) {
        emit resumePendingChanged();
        if (!current())
            return;
    }
    m_trackFromBeginning = settings.value(QStringLiteral("routing/gpxPassWholeRoute"), false).toBool();
    m_trackRouteConnections = settings.value(QStringLiteral("routing/gpxCalculateRouteParts"), true).toBool();
    m_trackRecalculateReverse = settings.value(QStringLiteral("routing/gpxRecalculateReverse"), true).toBool();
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
    return m_progressSession.remainingStops(m_stops, m_guiding || m_guidancePaused);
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
    const auto nextStop = m_guiding || m_guidancePaused ? m_progressSession.passed() : 0;
    if (nextStop < m_stops.size())
        return geoCoordinate(m_stops.at(nextStop));
    return accessibilityDestination();
}

QGeoCoordinate RoutePlanner::bearingTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_progressSession.passed() : 0;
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
    m_progressSession.initialize(m_route, m_stops);
    m_trackApproach.checkpoint(m_route.distance);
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
    if (!m_arrivalRecalculation.begin(m_destinationSet || followingTrack(),
                                      m_progressSession.latestFix().isValid(),
                                      {m_route, m_routeChoices, m_start, m_trackApproach.start(), m_stops}))
        return;
    ++m_resultPublication;
    emit arrivalPendingChanged();
    if (followingTrack())
        m_trackApproach.replaceStart(m_progressSession.latestFix());
    else
        m_start = {m_progressSession.latestFix().coordinate().longitude(), m_progressSession.latestFix().coordinate().latitude()};
    if (m_progressSession.passed() > 0) {
        m_stops = m_progressSession.remainingStops(m_stops);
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
    if (!resetNavigation(Reset::Clear))
        return false;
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
    const auto previousPassedStops = m_progressSession.passed();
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
        m_progressSession.observeStops(progress.passedStops, estimated, false);
    }
    if (m_progressSession.passed() != previousPassedStops)
        saveNavigation();
    if (m_progressSession.passed() != previousPassedStops) {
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
        for (auto i = previousPassedStops; i < m_progressSession.passed(); ++i) {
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
        if (m_progressSession.passed() > 0) {
            m_stops = m_progressSession.remainingStops(m_stops);
            m_progressSession.resetStops();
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
    if (m_progressSession.passed() == previousPassedStops && !progress.arrived && !progress.offRoute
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
        m_progressSession.reroute(m_route, m_stops, m_reroute.requestedStops());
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
    if (coverageRemoved && !m_recovery.pending() && m_profile != RouteProvider::aircraftProfile)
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
        m_start = point;
        if (m_destinationSet)
            calculate();
        else
            setState(PickDestination);
    } else if (m_state == PickDestination) {
        ++m_destinationChoicePublication;
        m_end = point;
        m_destinationSet = true;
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
    m_end = point;
    m_destinationSet = true;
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
    QList<QPointF> waypoints;
    for (const auto &point : points) {
        if (!geoCoordinate(point).isValid())
            return false;
        if (waypoints.isEmpty() || waypoints.constLast() != point)
            waypoints.append(point);
    }
    if (waypoints.size() < 2)
        return false;

    if (!resetNavigation(Reset::Clear))
        return false;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    m_start = waypoints.takeFirst();
    m_end = waypoints.takeLast();
    m_destinationSet = true;
    m_stops = std::move(waypoints);
    const auto stopsToPublish = m_stops;
    emit navigationTargetSelected(m_end);
    if (!current())
        return true;
    for (const auto &stop : stopsToPublish) {
        emit navigationTargetSelected(stop);
        if (!current())
            return true;
    }
    if (!m_stops.isEmpty()) {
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
    if (decision.operation == Operation::InsertOrdinary)
        return insertStop(point, action == 2 ? 2 : 0);
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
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
        m_progressSession.resetStops();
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
        if (!current())
            return true;
        emit nextTargetChanged();
        if (!current())
            return true;
        if (action != 0)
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
            m_start = point;
            if (followingTrack())
                m_trackApproach.replaceStart(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            if (m_destinationSet) {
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
            && alive->m_destinationSet && alive->m_end == point)
            emit nextTargetChanged();
        return true;
    }
    if (decision.operation == Operation::ReplaceDestination) {
        m_end = point;
        emit navigationTargetSelected(point);
        if (!current())
            return true;
        emit nextTargetChanged();
        if (current() && m_state != PickStart)
            calculate();
        return true;
    }
    if (decision.operation == Operation::InsertBeforeStart) {
        insertTarget();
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
        insertTarget();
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
        m_progressSession.latestFix().isValid(), m_calculation.busy(), m_progressSession.passed(), m_stops.size());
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
    m_stops.removeAt(decision.index);
    emit stopsChanged();
    if (!alive || alive->m_resultPublication != publication)
        return true;
    if (m_guiding || m_guidancePaused) {
        m_stops = stops();
        m_progressSession.resetStops();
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
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    if (delta.changed()) {
        m_stops = delta.stops;
        m_end = delta.end;
        if (delta.startChanged)
            m_start = *delta.start;
    }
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
    m_alarmIndex = {};
    m_routeChoices.clear();
    setState(Calculating);
    if (!current())
        return;
    emit routeChanged();
    if (!current())
        return;
    if (!m_recovery.restoring() || recoveryCurrent(m_recovery.attempt()))
        startCalculation(m_start, true);
}

void RoutePlanner::startCalculation(const QPointF &start, bool replacementRequest)
{
    const auto factory = [this, start] {
        auto options = optionsForProfile(m_profile);
        m_reroute.captureRequest(m_progressSession.passed());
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
