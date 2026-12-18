#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>

#include "RoutePlanner.h"
#include "RouteProjection.h"
#include "announcements/VoicePreferences.h"
#include "presentation/RouteDuration.h"

#include "tracks/Tracks.h"

#include <QLocale>
#include <QJsonArray>
#include <QJsonObject>
#include <QPdfWriter>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QTextDocument>
#include <QThread>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <limits>
#include <type_traits>
#include <utility>

namespace {
constexpr int keepInformingIntervals[] = {0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30};

bool isKeepInformingInterval(int minutes)
{
    return std::find(std::begin(keepInformingIntervals), std::end(keepInformingIntervals), minutes)
        != std::end(keepInformingIntervals);
}

void setNavigationFlag(const QString &profile, const QString &group, QSettings *settings,
                       QHash<QString, bool> &flags, bool value)
{
    flags.insert(profile, value);
    if (settings)
        settings->setValue(QStringLiteral("navigation/") + group + QLatin1Char('/') + profile, value);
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

// Android prepares ordinary track endpoints from non-empty segments, before
// joining or trimming the calculated route. Do not guess for special GPX
// formats, route-point selections, or selections whose raw indexes differ.
std::optional<std::pair<QPointF, QPointF>> ordinaryTrackEndpoints(
    const RouteProvider::TrackSelection &selection)
{
    const auto &document = *selection.document;
    if (selection.route >= 0 || document.creator == QStringLiteral("OsmAndRouterV2")
        || document.creator == QStringLiteral("OsmAndRouter")
        || document.creator.compare(QLatin1String("cloudmade"), Qt::CaseInsensitive) == 0)
        return {};
    QList<OsmAnd::Ref<OsmAnd::GpxDocument::TrkSegment>> segments;
    bool emptyBeforeSelection = false;
    int rawIndex = 0;
    for (const auto &track : document.tracks) {
        if (!track)
            return {};
        for (const auto &segment : track->segments) {
            if (!segment)
                return {};
            if (!segment->points.isEmpty() && !segment->routeSegments.isEmpty()
                && !segment->routeTypes.isEmpty())
                return {}; // Android's hasRoute() checks the whole file.
            if (segment->points.isEmpty() && rawIndex < selection.segment)
                emptyBeforeSelection = true;
            if ((selection.segment < 0 || rawIndex == selection.segment) && !segment->points.isEmpty())
                segments.append(segment);
            ++rawIndex;
        }
    }
    if (segments.isEmpty() || emptyBeforeSelection)
        return {};
    const auto &first = segments.first()->points.first();
    const auto &last = segments.last()->points.last();
    if (!first || !last
        || !QGeoCoordinate(first->position.latitude, first->position.longitude).isValid()
        || !QGeoCoordinate(last->position.latitude, last->position.longitude).isValid())
        return {};
    return std::pair(QPointF(first->position.longitude, first->position.latitude),
                     QPointF(last->position.longitude, last->position.latitude));
}


bool routeAgainstMovement(const RouteProvider::Route &route, const QGeoPositionInfo &fix)
{
    const double bearing = fix.attribute(QGeoPositionInfo::Direction);
    if (!std::isfinite(bearing) || route.points.size() < 2)
        return false;

    const auto location = fix.coordinate();
    qsizetype bestEdge = 0;
    double bestDistance = std::numeric_limits<double>::infinity();
    const auto coordinate = [&route](qsizetype index) {
        const auto point = route.points.at(index);
        return QGeoCoordinate(point.y(), point.x());
    };
    const auto end = std::min<qsizetype>(15, route.points.size() - 1);
    for (qsizetype edge = 0; edge < end; ++edge) {
        const auto projection = RouteProjection::ontoSegment(location, route.points.at(edge),
                                                             route.points.at(edge + 1)).coordinate;
        const double distance = location.distanceTo(projection);
        if (distance < bestDistance) {
            bestEdge = edge;
            bestDistance = distance;
        }
    }

    const auto projection = RouteProjection::ontoSegment(location, route.points.at(bestEdge),
                                                         route.points.at(bestEdge + 1)).coordinate;
    auto from = projection;
    auto ahead = coordinate(bestEdge + 1);
    double remaining = 100;
    for (auto index = bestEdge + 1; index < route.points.size(); ++index) {
        ahead = coordinate(index);
        const double length = from.distanceTo(ahead);
        if (length >= remaining) {
            ahead = from.atDistanceAndAzimuth(remaining, from.azimuthTo(ahead));
            break;
        }
        remaining -= length;
        from = ahead;
    }

    const auto against = [&](const QGeoCoordinate &point) {
        return location.distanceTo(point) > 1
            && std::abs(std::remainder(bearing - location.azimuthTo(point), 360.0)) > 90;
    };
    return against(coordinate(bestEdge + 1)) && against(ahead);
}

}

RoutePlanner::RoutePlanner(QObject *parent) : QObject(parent)
{
    m_gpsLostTimer.setSingleShot(true);
    m_gpsLostTimer.setInterval(18'000);
    connect(&m_gpsLostTimer, &QTimer::timeout, this, [this] {
        if (hasNewerGpsObservation())
            return;
        if (!m_guiding || m_simulatedNavigation || m_tunnelEstimated || m_latestMeasuredProgress.remaining <= 0)
            return;
        m_gpsLost = true;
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
    connect(&m_roadLookup, &QFutureWatcherBase::finished, this, [this] {
        QScopedValueRollback completing(m_completingRoadLookup, true);
        m_roadLookupPending = false;
        emit canAvoidRoadChanged();
        if (m_discardRoadLookup || !canAvoidRoad())
            return;
        if (const auto road = m_roadLookup.result())
            addAvoidedRoad(*road);
        else
            emit roadAvoidanceFailed(tr("No routable road was found near this point."));
    });
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        m_calculationInFlight = false;
        if (m_recalculate) {
            calculate();
            return;
        }
        if (m_discardCalculation)
            return;

        if (m_arrivalBeforeRecalculation) {
            const auto result = m_worker.result();
            if (!result.error.isEmpty()) {
                auto previous = std::move(*m_arrivalBeforeRecalculation);
                m_arrivalBeforeRecalculation.reset();
                m_route = std::move(previous.route);
                m_routeChoices = std::move(previous.alternatives);
                m_start = previous.start;
                m_trackStart = previous.trackStart;
                const bool stopsChangedDuringRecalculation = m_stops != previous.stops;
                m_stops = std::move(previous.stops);
                m_resuming = false;
                m_arrivalError = result.error;
                setState(Ready);
                emit routeChanged();
                if (stopsChangedDuringRecalculation)
                    emit stopsChanged();
                setArrivalPending(true);
                return;
            }
            m_arrivalBeforeRecalculation.reset();
        }
        if (m_rerouting) {
            finishReroute(m_worker.result());
            return;
        }
        m_route = m_worker.result();
        m_routeChoices.clear();
        m_routeAlternativeIndex = 0;
        if (m_route.error.isEmpty() && !m_route.alternatives.isEmpty()) {
            auto alternatives = std::move(m_route.alternatives);
            m_routeChoices.append(m_route);
            m_routeChoices.append(alternatives);
        }
        m_transitIndex = 0;
        m_rerouteStopOffset = 0;
        setState(m_route.error.isEmpty() ? Ready : Failed);
        if (m_route.error.isEmpty())
            emit routeCalculationSucceeded();
        emit routeChanged();
        emit nextTargetChanged();
        if (m_resuming) {
            m_resuming = false;
            const auto fix = m_latestFix;
            const bool quickAction = std::exchange(m_quickActionRecalculation, false);
            if (m_state == Ready) {
                initializeGuidance(m_restorePaused, !quickAction);
                if (quickAction)
                    emit guidanceRouteChanged();
                if (quickAction && fix.isValid()) {
                    if (m_guiding)
                        updatePosition(fix);
                    else
                        m_latestFix = fix;
                }
            } else {
                if (quickAction) {
                    m_guiding = false;
                    m_guidancePaused = false;
                    emit guidanceChanged();
                }
                if (m_settings && m_settings->contains(QStringLiteral("navigation/activeRoute"))) {
                    m_resumePending = true;
                    m_resumeRequested = false;
                    m_resumeBlocked = true;
                    m_resumeProblem = m_route.error;
                    emit resumePendingChanged();
                }
            }
        }
    });
}

RoutePlanner::~RoutePlanner()
{
    m_roadLookup.waitForFinished();
    m_worker.waitForFinished();
}

QVariantMap RoutePlanner::elevationChart() const
{
    if (m_state != Ready || !m_route.error.isEmpty() || publicTransport())
        return {};
    return Tracks::routeChart(m_route.gpx.get());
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
    if (m_rerouting)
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
    if (m_guiding && m_latestFix.isValid()) {
        updateNavigation(m_latestProgress, m_latestFix);
        const auto text = guidanceText(m_latestProgress);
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
    if (!m_applicationProfiles)
        return result;
    for (const auto &choice : m_applicationProfiles->availableRoutingChoices()) {
        if (!RouteProvider::supportsProfile(choice.routingProfile))
            continue;
        result.append(QVariantMap{{QStringLiteral("id"), choice.id},
                                  {QStringLiteral("name"), choice.name},
                                  {QStringLiteral("routingProfile"), choice.routingProfile}});
    }
    return result;
}

void RoutePlanner::reconcileApplicationRoutingProfile(const QString &preferred)
{
    if (m_applicationProfiles) {
        const auto choices = m_applicationProfiles->availableRoutingChoices();
        const auto active = m_applicationProfiles->active();
        const ApplicationProfiles::RoutingChoice *fallback = nullptr;
        for (const auto &choice : choices) {
            if (!RouteProvider::supportsProfile(choice.routingProfile)
                || (followingTrack() && choice.routingProfile == RouteProvider::transitProfile))
                continue;
            if (choice.id == preferred) {
                setSelectedApplicationProfile(choice.id);
                return;
            }
            if (!fallback || choice.id == active)
                fallback = &choice;
        }
        if (fallback) {
            setSelectedApplicationProfile(fallback->id);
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
        const auto rows = applicationRoutingProfiles();
        QString matching;
        const auto active = m_applicationProfiles->active();
        for (const auto &value : rows) {
            const auto row = value.toMap();
            if (row.value(QStringLiteral("routingProfile")).toString() != profile)
                continue;
            const auto id = row.value(QStringLiteral("id")).toString();
            if (id == m_selectedApplicationProfile) {
                matching = id;
                break;
            }
            if (matching.isEmpty() || id == active)
                matching = id;
        }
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
    m_discardRoadLookup = true;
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
    m_routeAlternativeIndex = index;
    m_route = m_routeChoices.at(index);
    emit routeChanged();
}

bool RoutePlanner::offRouteRecalculation() const
{
    return m_offRouteRecalculation.value(m_profile, true);
}

bool RoutePlanner::snapToRoad() const
{
    const bool defaultValue = m_profile == QStringLiteral("car") || m_profile == QStringLiteral("truck")
        || m_profile == QStringLiteral("motorcycle") || m_profile == QStringLiteral("bicycle")
        || m_profile == QStringLiteral("moped") || m_profile == QStringLiteral("pedestrian");
    return m_snapToRoad.value(m_profile, defaultValue);
}

void RoutePlanner::setSnapToRoad(bool enabled)
{
    if (enabled == snapToRoad())
        return;
    setNavigationFlag(m_profile, QStringLiteral("snapToRoad"), m_settings, m_snapToRoad, enabled);
    emit snapToRoadChanged();
}

QGeoPositionInfo RoutePlanner::displayPosition(const QGeoPositionInfo &fix, bool *snapped) const
{
    if (snapped)
        *snapped = false;
    const auto *progress = progressForFix(fix);
    if (!snapToRoad() || !progress || progress->offRoute || m_rerouting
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

void RoutePlanner::setOffRouteRecalculation(bool enabled)
{
    if (enabled == offRouteRecalculation())
        return;
    m_offRouteRecalculation.insert(m_profile, enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/offRouteRecalculation/") + m_profile, enabled);
    emit routingOptionsChanged();
}

bool RoutePlanner::wrongDirectionRecalculation() const
{
    return m_wrongDirectionRecalculation.value(m_profile, true);
}

void RoutePlanner::setWrongDirectionRecalculation(bool enabled)
{
    if (enabled == wrongDirectionRecalculation())
        return;
    m_wrongDirectionRecalculation.insert(m_profile, enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/wrongDirectionRecalculation/") + m_profile, enabled);
    emit routingOptionsChanged();
}

double RoutePlanner::routeRecalculationDistance() const
{
    return m_routeRecalculationDistance.value(m_profile, 0);
}

void RoutePlanner::setRouteRecalculationDistance(double distance)
{
    if (!std::isfinite(distance) || distance < 0 || distance > 1609 || distance == routeRecalculationDistance())
        return;
    m_routeRecalculationDistance.insert(m_profile, distance);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/recalculationDistance/") + m_profile, distance);
    emit routingOptionsChanged();
}

QString RoutePlanner::summary() const
{
    if (const auto *itinerary = transitItinerary())
        return tr("%1 · %2 walking · %n transfer(s)", nullptr, itinerary->transfers)
            .arg(RoutePresentation::formatDuration(itinerary->duration),
                 formatDistance(itinerary->walkingDistance));
    if (m_route.points.isEmpty())
        return {};
    return tr("%1 · %2").arg(formatDistance(m_route.distance),
                              RoutePresentation::formatDuration(m_route.duration));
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
    QVariantList steps;
    const auto edgeCount = m_route.edgeTimes.size();
    for (qsizetype i = 0; i < m_route.steps.size(); ++i) {
        const auto &step = m_route.steps.at(i);
        const auto first = std::clamp(step.pointIndex, qsizetype(0), edgeCount);
        const auto last = i + 1 < m_route.steps.size()
            ? std::clamp(m_route.steps.at(i + 1).pointIndex, first, edgeCount)
            : edgeCount;
        double duration = 0;
        for (auto edge = first; edge < last; ++edge)
            duration += m_route.edgeTimes.at(edge);
        const auto description = duration < 60
            ? tr("%n sec", nullptr, qRound(duration)) : RoutePresentation::formatDuration(duration);
        steps.append(QVariantMap{
            {QStringLiteral("location"), step.location},
            {QStringLiteral("instruction"), step.instruction},
            {QStringLiteral("distance"), step.distance},
            {QStringLiteral("duration"), duration},
            {QStringLiteral("description"), step.distance > 0
                ? tr("%1 · %2").arg(formatDistance(step.distance), description) : description},
            {QStringLiteral("caption"), tr("%1 · %2").arg(step.instruction, description)}
        });
    }
    return steps;
}

const QList<QPointF> &RoutePlanner::points() const
{
    return m_route.points;
}

const QList<RouteProvider::Alarm> &RoutePlanner::alarms() const
{
    return m_route.alarms;
}

QSet<qsizetype> RoutePlanner::duplicateAlarmIndexes() const
{
    // Android groups cameras together and railway crossings separately,
    // comparing each candidate with the last accepted alarm in its group.
    QSet<qsizetype> duplicates;
    std::optional<QGeoCoordinate> previousCamera;
    std::optional<QGeoCoordinate> previousRailway;
    for (qsizetype index = 0; index < m_route.alarms.size(); ++index) {
        const auto &alarm = m_route.alarms.at(index);
        const bool camera = alarm.type == RouteProvider::AlarmType::SpeedCamera
            || alarm.type == RouteProvider::AlarmType::RedLightCamera;
        const bool railway = alarm.type == RouteProvider::AlarmType::RailwayCrossing;
        if ((!camera && !railway) || alarm.first < 0 || alarm.last < alarm.first
            || alarm.last >= m_route.points.size())
            continue;
        const auto point = m_route.points.at(alarm.first);
        const QGeoCoordinate location(point.y(), point.x());
        if (!location.isValid())
            continue;
        auto &previous = camera ? previousCamera : previousRailway;
        if (previous && previous->distanceTo(location) < (camera ? 150.0 : 50.0))
            duplicates.insert(index);
        else
            previous = location;
    }
    return duplicates;
}

double RoutePlanner::distanceToRoutePoint(qsizetype point) const
{
    return m_progress.distanceToPoint(m_latestMeasuredProgress, point);
}


QList<double> RoutePlanner::simulationSpeeds() const
{
    QList<double> speeds;
    speeds.reserve(std::max<qsizetype>(0, m_route.points.size() - 1));
    const double fallback = RouteProvider::profileSpeed(m_profile);
    for (qsizetype edge = 0; edge + 1 < m_route.points.size(); ++edge) {
        double speed = fallback;
        const double time = m_route.edgeTimes.value(edge);
        if (time > 0) {
            const auto first = m_route.points.at(edge);
            const auto second = m_route.points.at(edge + 1);
            speed = QGeoCoordinate(first.y(), first.x()).distanceTo({second.y(), second.x()}) / time;
        }
        const double limit = m_route.maximumSpeedAt(edge);
        if (limit > 0 && limit < 40.0)
            speed = std::min(speed, limit);
        speeds.append(speed);
    }
    return speeds;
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
    return m_showArrivalTime.value(m_profile, true);
}

RoutePlanner::ArrivalDistance RoutePlanner::arrivalDistance() const
{
    return m_arrivalDistances.value(autoFollowProfile(), m_arrivalDistances.value(m_profile, ArrivalNormal));
}

void RoutePlanner::setArrivalDistance(ArrivalDistance choice)
{
    if (choice < ArrivalEarly || choice > ArrivalVeryLate || choice == arrivalDistance())
        return;
    m_arrivalDistances.insert(autoFollowProfile(), choice);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/arrivalDistance/") + autoFollowProfile(), int(choice));
    emit arrivalDistanceChanged();
}


void RoutePlanner::setShowArrivalTime(bool show)
{
    if (show == showArrivalTime())
        return;
    setNavigationFlag(m_profile, QStringLiteral("showArrivalTime"), m_settings, m_showArrivalTime, show);
    emit showArrivalTimeChanged();
}

bool RoutePlanner::showIntermediateArrivalTime() const
{
    return m_showIntermediateArrivalTime.value(m_profile, true);
}

void RoutePlanner::setShowIntermediateArrivalTime(bool show)
{
    if (show == showIntermediateArrivalTime())
        return;
    setNavigationFlag(m_profile, QStringLiteral("showIntermediateArrivalTime"), m_settings,
                      m_showIntermediateArrivalTime, show);
    emit showIntermediateArrivalTimeChanged();
}

bool RoutePlanner::voiceMuted() const
{
    return m_voiceMuted.value(autoFollowProfile(), m_voiceMuted.value(m_profile));
}

QString RoutePlanner::voiceProvider() const
{
    return m_voiceProviders.value(autoFollowProfile(), m_voiceProviders.value(m_profile, QStringLiteral("auto")));
}

void RoutePlanner::setVoiceProvider(const QString &provider)
{
    if (provider != QStringLiteral("auto") && provider != QStringLiteral("disabled")
        && !m_voiceEngines.contains(provider))
        return;
    if (provider == voiceProvider())
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voiceProviders.insert(autoFollowProfile(), provider);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/voiceProvider/") + autoFollowProfile(), provider);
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

bool RoutePlanner::speakStreetNames() const
{
    return m_speakStreetNames.value(autoFollowProfile(), m_speakStreetNames.value(m_profile, true));
}

void RoutePlanner::setSpeakStreetNames(bool enabled)
{
    if (enabled == speakStreetNames())
        return;
    setNavigationFlag(autoFollowProfile(), QStringLiteral("speakStreetNames"), m_settings,
                      m_speakStreetNames, enabled);
    emit speakStreetNamesChanged();
}

bool RoutePlanner::speakExitNumbers() const
{
    return m_speakExitNumbers.value(autoFollowProfile(), m_speakExitNumbers.value(m_profile, true));
}

void RoutePlanner::setSpeakExitNumbers(bool enabled)
{
    if (enabled == speakExitNumbers())
        return;
    setNavigationFlag(autoFollowProfile(), QStringLiteral("speakExitNumbers"), m_settings,
                      m_speakExitNumbers, enabled);
    emit speakExitNumbersChanged();
}

bool RoutePlanner::turnByTurnDirections() const
{
    return m_turnByTurnDirections.value(autoFollowProfile(), m_turnByTurnDirections.value(m_profile, true));
}

bool RoutePlanner::speakGpsStatus() const
{
    return m_speakGpsStatus.value(autoFollowProfile(), m_speakGpsStatus.value(m_profile, true));
}

void RoutePlanner::setSpeakGpsStatus(bool enabled)
{
    if (enabled == speakGpsStatus())
        return;
    setNavigationFlag(autoFollowProfile(), QStringLiteral("speakGpsStatus"), m_settings,
                      m_speakGpsStatus, enabled);
    emit speakGpsStatusChanged();
}

void RoutePlanner::setTurnByTurnDirections(bool enabled)
{
    if (enabled == turnByTurnDirections())
        return;
    setNavigationFlag(autoFollowProfile(), QStringLiteral("turnByTurnDirections"), m_settings,
                      m_turnByTurnDirections, enabled);
    emit turnByTurnDirectionsChanged();
}

int RoutePlanner::keepInforming() const
{
    return m_keepInforming.value(autoFollowProfile(), m_keepInforming.value(m_profile, 0));
}

void RoutePlanner::setKeepInforming(int minutes)
{
    if (!isKeepInformingInterval(minutes) || minutes == keepInforming())
        return;
    m_keepInforming.insert(autoFollowProfile(), minutes);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/keepInforming/") + autoFollowProfile(), minutes);
    emit keepInformingChanged();
}

double RoutePlanner::speedLimitTolerance() const
{
    return m_speedLimitTolerances.value(autoFollowProfile(), m_speedLimitTolerances.value(m_profile, 5.0));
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
    if (!std::isfinite(value))
        return;
    value = std::clamp(value, minimumSpeedLimitTolerance(), maximumSpeedLimitTolerance());
    if (qFuzzyCompare(value + 1, speedLimitTolerance() + 1))
        return;
    m_announcements.clearPendingSpeedWarning();
    m_speedLimitTolerances.insert(autoFollowProfile(), value);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/speedLimitTolerance/") + autoFollowProfile(), value);
    emit speedLimitToleranceChanged();
}

bool RoutePlanner::alwaysShowSpeedLimit() const
{
    return m_alwaysShowSpeedLimit.value(autoFollowProfile(), m_alwaysShowSpeedLimit.value(m_profile));
}

void RoutePlanner::setAlwaysShowSpeedLimit(bool always)
{
    if (always == alwaysShowSpeedLimit())
        return;
    setNavigationFlag(autoFollowProfile(), QStringLiteral("alwaysShowSpeedLimit"), m_settings,
                      m_alwaysShowSpeedLimit, always);
    emit alwaysShowSpeedLimitChanged();
}

RoutePlanner::AutoZoomScale RoutePlanner::autoZoomScale() const
{
    const bool driving = m_profile == QLatin1String("car") || m_profile == QLatin1String("truck")
        || m_profile == QLatin1String("motorcycle");
    return m_autoZoomScales.value(m_profile, driving ? ZoomFar : ZoomOff);
}

static bool validAutoFollowDelay(int seconds)
{
    return QList<int>{0, 5, 10, 15, 20, 25, 30, 45, 60, 90}.contains(seconds);
}

int RoutePlanner::autoFollowDelay() const
{
    const bool follows = m_profile == QLatin1String("car") || m_profile == QLatin1String("truck")
        || m_profile == QLatin1String("motorcycle") || m_profile == QLatin1String("bicycle")
        || m_profile == QLatin1String("moped");
    return m_autoFollowDelays.value(autoFollowProfile(), follows ? 15 : 0);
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
    if (!validAutoFollowDelay(seconds) || seconds == autoFollowDelay())
        return;
    m_autoFollowDelays.insert(autoFollowProfile(), seconds);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/autoFollow/") + autoFollowProfile(), seconds);
    emit autoFollowDelayChanged();
}

void RoutePlanner::setAutoZoomScale(AutoZoomScale scale)
{
    if (scale < ZoomOff || scale > ZoomFarthest || scale == autoZoomScale())
        return;
    m_autoZoomScales.insert(m_profile, scale);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/autoZoom/") + m_profile, int(scale));
    emit autoZoomScaleChanged();
}

void RoutePlanner::toggleQuickActionAutoZoom()
{
    const auto key = QStringLiteral("navigation/autoZoomPrevious/") + m_profile;
    if (autoZoomScale() != ZoomOff) {
        m_previousAutoZoomScales.insert(m_profile, autoZoomScale());
        if (m_settings)
            m_settings->setValue(key, int(autoZoomScale()));
        setAutoZoomScale(ZoomOff);
    } else {
        const int previous = m_settings ? m_settings->value(key, int(ZoomFar)).toInt()
                                        : int(m_previousAutoZoomScales.value(m_profile, ZoomFar));
        setAutoZoomScale(previous >= ZoomClose && previous <= ZoomFarthest
                             ? AutoZoomScale(previous) : ZoomFar);
    }
}

int RoutePlanner::manualZoomPauseMs() const
{
    return m_profile == QLatin1String("car") || m_profile == QLatin1String("truck")
        || m_profile == QLatin1String("motorcycle") || m_profile == QLatin1String("bicycle") ? 15000 : 4500;
}

std::optional<NavigationZoom::Maneuver> RoutePlanner::autoZoomManeuver() const
{
    if (!m_guiding || m_latestProgress.offRoute || m_latestProgress.arrived || m_latestProgress.immediateStep < 0)
        return {};
    return NavigationZoom::Maneuver{m_latestProgress.immediateStep, m_latestProgress.nextTurn};
}

void RoutePlanner::setVoiceMuted(bool muted)
{
    if (muted == voiceMuted())
        return;
    m_announcements.clearPendingSpeedWarning();
    setNavigationFlag(autoFollowProfile(), QStringLiteral("voiceMute"), m_settings, m_voiceMuted, muted);
    if (muted)
        emit stopSpeaking();
    emit voiceMutedChanged();
}

void RoutePlanner::setSettings(QSettings &settings)
{
    m_settings = &settings;
    if (m_applicationProfiles)
        reconcileApplicationRoutingProfile(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString());
    m_resumePending = settings.contains(QStringLiteral("navigation/activeRoute"));
    m_resumeBlocked = false;
    m_resumeRequested = false;
    emit resumePendingChanged();
    m_trackFromBeginning = settings.value(QStringLiteral("routing/gpxPassWholeRoute"), false).toBool();
    m_trackRouteConnections = settings.value(QStringLiteral("routing/gpxCalculateRouteParts"), true).toBool();
    m_trackRecalculateReverse = settings.value(QStringLiteral("routing/gpxRecalculateReverse"), true).toBool();
    m_routingOptions.clear();
    m_offRouteRecalculation.clear();
    settings.beginGroup(QStringLiteral("routing/offRouteRecalculation"));
    for (const auto &profile : settings.childKeys())
        m_offRouteRecalculation.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_wrongDirectionRecalculation.clear();
    settings.beginGroup(QStringLiteral("routing/wrongDirectionRecalculation"));
    for (const auto &profile : settings.childKeys())
        m_wrongDirectionRecalculation.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_routeRecalculationDistance.clear();
    settings.beginGroup(QStringLiteral("routing/recalculationDistance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double distance = settings.value(profile).toDouble(&valid);
        if (valid && std::isfinite(distance) && distance >= 0 && distance <= 1609)
            m_routeRecalculationDistance.insert(profile, distance);
    }
    settings.endGroup();
    const auto readOptions = [&](const QString &category, auto member) {
        settings.beginGroup(QStringLiteral("routing/") + category);
        for (const auto &profile : settings.childGroups()) {
            settings.beginGroup(profile);
            auto &values = m_routingOptions[profile].*member;
            using Value = typename std::decay_t<decltype(values)>::mapped_type;
            for (const auto &id : settings.childKeys()) {
                const auto value = settings.value(id);
                if (value.canConvert<Value>())
                    values.insert(id, value.value<Value>());
            }
            settings.endGroup();
        }
        settings.endGroup();
    };
    readOptions(QStringLiteral("switches"), &RouteProvider::Options::switches);
    readOptions(QStringLiteral("groups"), &RouteProvider::Options::groups);
    readOptions(QStringLiteral("dimensions"), &RouteProvider::Options::dimensions);
    readOptions(QStringLiteral("numericChoices"), &RouteProvider::Options::numericChoices);
    settings.beginGroup(QStringLiteral("routing/calculationMethod"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int method = settings.value(profile).toInt(&valid);
        if (valid && method >= Automatic && method <= FastOnly && RouteProvider::supportsFastRouting(profile))
            m_routingOptions[profile].calculationMethod = static_cast<RouteProvider::CalculationMethod>(method);
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("routing/considerTemporaryLimitations"));
    for (const auto &profile : settings.childKeys()) {
        if (RouteProvider::usesOfflineRouter(profile))
            m_routingOptions[profile].considerTemporaryLimitations = settings.value(profile).toBool();
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("routing/avoidedRoads"));
    for (const auto &profile : settings.childKeys()) {
        for (const auto &value : settings.value(profile).toList()) {
            const auto row = value.toMap();
            bool idValid = false;
            const auto id = row.value(QStringLiteral("id")).toLongLong(&idValid);
            const auto location = row.value(QStringLiteral("location"));
            const auto point = location.toPointF();
            if (idValid && location.canConvert<QPointF>() && QGeoCoordinate(point.y(), point.x()).isValid()) {
                m_routingOptions[profile].avoidedRoads.append(
                    {id, point, row.value(QStringLiteral("name")).toString()});
            }
        }
    }
    settings.endGroup();
    const auto readNavigationFlags = [&](const QString &group, auto &flags) {
        flags.clear();
        settings.beginGroup(QStringLiteral("navigation/") + group);
        for (const auto &profile : settings.childKeys())
            flags.insert(profile, settings.value(profile).toBool());
        settings.endGroup();
    };
    readNavigationFlags(QStringLiteral("voiceMute"), m_voiceMuted);
    m_voiceProviders.clear();
    settings.beginGroup(QStringLiteral("navigation/voiceProvider"));
    for (const auto &profile : settings.childKeys()) {
        const auto provider = settings.value(profile).toString();
        if (!provider.isEmpty())
            m_voiceProviders.insert(profile, provider);
    }
    settings.endGroup();
    readNavigationFlags(QStringLiteral("speakStreetNames"), m_speakStreetNames);
    readNavigationFlags(QStringLiteral("speakExitNumbers"), m_speakExitNumbers);
    readNavigationFlags(QStringLiteral("turnByTurnDirections"), m_turnByTurnDirections);
    m_keepInforming.clear();
    settings.beginGroup(QStringLiteral("navigation/keepInforming"));
    for (const auto &profile : settings.childKeys()) {
        const int minutes = settings.value(profile).toInt();
        if (isKeepInformingInterval(minutes))
            m_keepInforming.insert(profile, minutes);
    }
    settings.endGroup();
    m_spokenWarnings.clear();
    readNavigationFlags(QStringLiteral("speakGpsStatus"), m_speakGpsStatus);
    m_speedLimitTolerances.clear();
    settings.beginGroup(QStringLiteral("navigation/speedLimitTolerance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double value = settings.value(profile).toDouble(&valid);
        if (valid && std::isfinite(value) && value >= -10.0 && value <= 20.0)
            m_speedLimitTolerances.insert(profile, value);
    }
    settings.endGroup();
    VoicePreferences::loadSpokenWarnings(settings, m_spokenWarnings);
    readNavigationFlags(QStringLiteral("showArrivalTime"), m_showArrivalTime);
    readNavigationFlags(QStringLiteral("showIntermediateArrivalTime"), m_showIntermediateArrivalTime);
    readNavigationFlags(QStringLiteral("snapToRoad"), m_snapToRoad);
    m_arrivalDistances.clear();
    settings.beginGroup(QStringLiteral("navigation/arrivalDistance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int choice = settings.value(profile).toInt(&valid);
        if (valid && choice >= ArrivalEarly && choice <= ArrivalVeryLate)
            m_arrivalDistances.insert(profile, static_cast<ArrivalDistance>(choice));
    }
    settings.endGroup();
    readNavigationFlags(QStringLiteral("alwaysShowSpeedLimit"), m_alwaysShowSpeedLimit);
    m_autoZoomScales.clear();
    settings.beginGroup(QStringLiteral("navigation/autoZoom"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int scale = settings.value(profile).toInt(&valid);
        if (valid && scale >= ZoomOff && scale <= ZoomFarthest)
            m_autoZoomScales.insert(profile, static_cast<AutoZoomScale>(scale));
    }
    settings.endGroup();
    m_autoFollowDelays.clear();
    settings.beginGroup(QStringLiteral("navigation/autoFollow"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int seconds = settings.value(profile).toInt(&valid);
        if (valid && validAutoFollowDelay(seconds))
            m_autoFollowDelays.insert(profile, seconds);
    }
    settings.endGroup();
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
    return m_guiding && m_progressFix == fix && m_latestProgress.matchedEdge >= 0
        ? &m_latestProgress : nullptr;
}

QGeoCoordinate RoutePlanner::nextTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_passedStops : 0;
    if (nextStop < m_stops.size()) {
        const auto &point = m_stops.at(nextStop);
        return {point.y(), point.x()};
    }
    if (m_destinationSet)
        return {m_end.y(), m_end.x()};
    if (followingTrack() && !m_route.points.isEmpty()) {
        const auto &point = m_route.points.constLast();
        return {point.y(), point.x()};
    }
    return {};
}

QGeoCoordinate RoutePlanner::bearingTarget() const
{
    const auto nextStop = m_guiding || m_guidancePaused ? m_passedStops : 0;
    if (nextStop < m_stops.size()) {
        const auto &point = m_stops.at(nextStop);
        return {point.y(), point.x()};
    }
    return m_destinationSet ? QGeoCoordinate(m_end.y(), m_end.x()) : QGeoCoordinate();
}

QGeoCoordinate RoutePlanner::routeStart() const
{
    if (!m_destinationSet || m_state == Idle || m_state == PickStart || followingTrack())
        return {};
    return {m_start.y(), m_start.x()};
}

QGeoCoordinate RoutePlanner::accessibilityDestination() const
{
    if (m_destinationSet)
        return {m_end.y(), m_end.x()};
    if (followingTrack() && !m_route.points.isEmpty()) {
        const auto &point = m_route.points.constLast();
        return {point.y(), point.x()};
    }
    return {};
}

QGeoCoordinate RoutePlanner::accessibilityDirectionTarget() const
{
    if (!m_guiding)
        return accessibilityDestination();
    const auto step = m_latestProgress.immediateStep;
    if (step < 0 || step >= m_route.steps.size())
        return {};
    const auto &point = m_route.steps.at(step).location;
    return {point.y(), point.x()};
}

bool RoutePlanner::followingTrack() const
{
    return bool(m_track.document);
}

bool RoutePlanner::trackUsesRoutePoints() const
{
    if (!m_track.document)
        return false;
    if (m_track.route >= 0)
        return true;
    if (m_track.segment >= 0)
        return false;
    for (const auto &track : m_track.document->tracks)
        for (const auto &segment : track->segments)
            if (!segment->points.isEmpty())
                return false;
    return !m_track.document->routes.isEmpty();
}

bool RoutePlanner::trackHasSavedRoute() const
{
    if (!m_track.document || m_track.route >= 0
        || m_track.document->creator != QStringLiteral("OsmAndRouterV2"))
        return false;
    int index = 0;
    for (const auto &track : m_track.document->tracks)
        for (const auto &segment : track->segments) {
            if ((m_track.segment < 0 || m_track.segment == index) && !segment->routeSegments.isEmpty())
                return true;
            ++index;
        }
    return false;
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
        m_settings->remove(QStringLiteral("navigation/activeRoute"));
}

void RoutePlanner::saveNavigation()
{
    if (!m_settings || (!m_guiding && !m_guidancePaused))
        return;
    QVariantMap saved{{QStringLiteral("profile"), m_profile},
                      {QStringLiteral("paused"), m_guidancePaused}};
    if (followingTrack()) {
        if (m_trackFile.isEmpty()) {
            clearNavigation();
            return;
        }
        saved.insert(QStringLiteral("track"), m_trackFile);
        if (!m_destinationSet && !m_route.points.isEmpty())
            saved.insert(QStringLiteral("destination"), m_route.points.constLast());
        saved.insert(QStringLiteral("segment"), m_track.segment);
        saved.insert(QStringLiteral("route"), m_track.route);
        saved.insert(QStringLiteral("reverse"), m_track.reverse);
        saved.insert(QStringLiteral("fromBeginning"), m_trackFromBeginning);
        saved.insert(QStringLiteral("routeConnections"), m_trackRouteConnections);
        saved.insert(QStringLiteral("connectRoutePointsStraight"), m_track.connectRoutePointsStraight);
        if (m_trackRemaining >= 0 && std::isfinite(m_trackRemaining))
            saved.insert(QStringLiteral("remaining"), m_trackRemaining);
    } else if (!m_destinationSet) {
        clearNavigation();
        return;
    }
    if (m_destinationSet) {
        saved.insert(QStringLiteral("destination"), m_end);
        if (followingTrack())
            saved.insert(QStringLiteral("trackTargets"), true);
        QVariantList stops;
        for (qsizetype i = m_passedStops; i < m_stops.size(); ++i)
            stops.append(m_stops.at(i));
        saved.insert(QStringLiteral("stops"), stops);
    }
    m_settings->setValue(QStringLiteral("navigation/activeRoute"), saved);
    m_settings->sync();
}

void RoutePlanner::restoreNavigation(Tracks *tracks, const QGeoPositionInfo &fix)
{
    if (!m_resumePending || !m_settings)
        return;
    m_resumeTracks = tracks;
    m_resumeFix = fix;
    const auto saved = m_settings->value(QStringLiteral("navigation/activeRoute")).toMap();
    const auto profile = saved.value(QStringLiteral("profile")).toString();
    const auto file = saved.value(QStringLiteral("track")).toString();
    const auto destination = saved.value(QStringLiteral("destination"));
    const auto validPoint = [](const QVariant &value) {
        if (!value.canConvert<QPointF>())
            return false;
        const auto point = value.toPointF();
        return QGeoCoordinate(point.y(), point.x()).isValid();
    };
    bool valid = RouteProvider::supportsProfile(profile) && profile != RouteProvider::transitProfile;
    if (!file.isEmpty()) {
        bool segmentOk = false, routeOk = false;
        const int segment = saved.value(QStringLiteral("segment")).toInt(&segmentOk);
        const int route = saved.value(QStringLiteral("route")).toInt(&routeOk);
        valid = valid && segmentOk && routeOk && segment >= -1 && route >= -1;
    }
    if (file.isEmpty() || saved.value(QStringLiteral("trackTargets")).toBool()) {
        valid = valid && validPoint(destination);
        for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
            valid = valid && validPoint(stop);
    }
    QString problem;
    bool blocked = false;
    auto document = !file.isEmpty() && tracks ? tracks->documentForFile(file) : nullptr;
    const bool canRestoreDestination = validPoint(destination);
    if (!valid) {
        problem = tr("Saved navigation data is invalid.");
        blocked = true;
    } else if (!file.isEmpty() && !document && !canRestoreDestination) {
        problem = tr("The saved track is unavailable.");
        blocked = true;
    } else if (!fix.isValid()) {
        problem = tr("Waiting for your location.");
    } else {
        if (document && canRestoreDestination) {
            const int segment = saved.value(QStringLiteral("segment")).toInt();
            const int route = saved.value(QStringLiteral("route")).toInt();
            qsizetype selectedPoints = 0;
            if (route >= 0) {
                if (route < document->routes.size())
                    selectedPoints = document->routes.at(route)->points.size();
            } else {
                int index = 0;
                for (const auto &track : document->tracks) {
                    for (const auto &entry : track->segments) {
                        if (segment < 0 || segment == index)
                            selectedPoints += entry->points.size();
                        ++index;
                    }
                }
                if (segment < 0 && selectedPoints == 0) {
                    for (const auto &entry : document->routes)
                        selectedPoints += entry->points.size();
                }
            }
            // A file can still exist after its selected route/segment was
            // removed. Use the same destination fallback as a missing file.
            if (selectedPoints < 2)
                document.reset();
        }
        if (!file.isEmpty() && !document && !canRestoreDestination) {
            problem = tr("The saved track could not be opened.");
            blocked = true;
        } else if (!document && RouteProvider::usesOfflineRouter(profile) && m_maps.isEmpty()) {
            problem = tr("Offline maps are unavailable.");
            blocked = true;
        }
    }
    if (m_resumeProblem != problem) {
        m_resumeProblem = problem;
        emit resumePendingChanged();
    }
    if (!problem.isEmpty()) {
        m_resumeBlocked |= blocked;
        m_resumeRequested = false;
        return;
    }
    if (m_resumeBlocked && !m_resumeRequested)
        return;

    m_resumePending = false;
    m_resumeRequested = false;
    m_resumeBlocked = false;
    emit resumePendingChanged();
    clear();
    setProfile(profile);
    m_settings->setValue(QStringLiteral("navigation/activeRoute"), saved);
    m_settings->sync();
    m_resuming = true;
    m_restorePaused = saved.value(QStringLiteral("paused")).toBool();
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
        m_trackStart = fix;
        m_trackFile = file;
        bool remainingOk = false;
        const auto remaining = saved.value(QStringLiteral("remaining")).toDouble(&remainingOk);
        m_trackRemaining = remainingOk && std::isfinite(remaining) && remaining >= 0 ? remaining : -1;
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
    if (!m_resumePending)
        return;
    m_resumeRequested = true;
    restoreNavigation(m_resumeTracks, m_resumeFix);
}

void RoutePlanner::discardSavedNavigation()
{
    if (m_resumePending)
        clear();
}

void RoutePlanner::startGuidance()
{
    if (m_state != Ready || m_guiding || publicTransport())
        return;
    if (!m_guidancePaused) {
        initializeGuidance(false);
        return;
    }

    m_guidancePaused = false;
    m_guiding = true;
    m_guidance = tr("Waiting for your location…");
    m_announcements.resetRecalculation();
    m_announcements.resetSpeedWarning();
    saveNavigation();
    emit guidanceChanged();
    emit guidanceResumed();
    if (m_guiding && m_latestFix.isValid())
        updatePosition(m_latestFix);
}

void RoutePlanner::initializeGuidance(bool paused, bool restarting)
{
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch();
    setArrivalPending(false);
    m_discardRoadLookup = true;
    m_progress.reset(m_route, m_stops.sliced(std::min(m_rerouteStopOffset, m_stops.size())));
    m_latestFix = {};
    m_progressFix = {};
    m_latestProgress = {};
    m_latestMeasuredProgress = {};
    m_trackRemaining = m_route.distance;
    m_announcements.reset();
    m_announcements.resetSpeedWarning();
    m_announcements.resetRecalculation();
    resetRouteWarnings();
    m_deviationRepeatAfter = 0;
    emit stopSpeaking();
    m_passedStops = m_rerouteStopOffset;
    m_rerouteWait = 0;
    m_rerouteFinished.invalidate();
    m_guiding = !paused;
    m_guidancePaused = paused;
    saveNavigation();
    setRouteEdge(-1);
    m_guidance = paused ? tr("Navigation paused") : tr("Waiting for your location…");
    emit guidanceChanged();
    if (!paused) {
        if (restarting)
            emit guidanceStarted();
        announceRoute(false);
    }
}

void RoutePlanner::pauseGuidance()
{
    if (!m_guiding || m_arrivalPending)
        return;
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_guiding = false;
    m_guidancePaused = true;
    if (m_quickActionRecalculation)
        m_restorePaused = true;
    if (m_rerouting) {
        m_rerouting = false;
        m_discardCalculation = true;
    }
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
    ++m_guidanceGeneration;
    resetGpsObservation();
    m_arrivalBeforeRecalculation.reset();
    m_arrivalError.clear();
    setArrivalPending(false);
    m_resumePending = false;
    m_resumeRequested = false;
    m_resumeBlocked = false;
    m_resumeProblem.clear();
    emit resumePendingChanged();
    if (m_resuming) {
        m_resuming = false;
        m_quickActionRecalculation = false;
        m_discardCalculation = true;
        m_recalculate = false;
        if (m_state == Calculating)
            setState(Idle);
    }
    clearNavigation();
    if ((m_guiding || m_guidancePaused) && m_passedStops > 0) {
        m_stops = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        emit stopsChanged();
    }
    if (!m_guiding && !m_guidancePaused && m_guidance.isEmpty())
        return;
    m_guiding = false;
    m_guidancePaused = false;
    setRouteEdge(-1);
    emit stopSpeaking();
    if (m_rerouting) {
        m_rerouting = false;
        m_discardCalculation = true;
    }
    m_guidance.clear();
    if (!m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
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
    m_arrivalError.clear();
    setArrivalPending(false);
}

void RoutePlanner::recalculateAfterArrival()
{
    if (!m_arrivalPending || (!m_destinationSet && !followingTrack()) || !m_latestFix.isValid())
        return;
    m_arrivalError.clear();
    m_arrivalBeforeRecalculation = ArrivalRecalculationSnapshot{
        m_route, m_routeChoices, m_start, m_trackStart, m_stops};
    setArrivalPending(false);
    if (followingTrack())
        m_trackStart = m_latestFix;
    else
        m_start = {m_latestFix.coordinate().longitude(), m_latestFix.coordinate().latitude()};
    if (m_passedStops > 0) {
        m_stops = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
        emit stopsChanged();
    }
    m_resuming = true;
    m_restorePaused = false;
    calculate();
}

bool RoutePlanner::saveTrack(Tracks *tracks, const QString &name, bool shown)
{
    return tracks && canSaveTrack() && tracks->saveRoute(*m_route.gpx, name, shown);
}

bool RoutePlanner::exportDirections(const QUrl &file) const
{
    const auto directions = steps();
    if (!file.isLocalFile() || publicTransport() || directions.isEmpty())
        return false;

    QSaveFile output(file.toLocalFile());
    if (!output.open(QIODevice::WriteOnly))
        return false;

    const auto title = tr("Route directions");
    QString html = QStringLiteral("<h1>%1</h1><p>%2</p><ol>")
        .arg(title.toHtmlEscaped(), summary().toHtmlEscaped());
    for (const auto &direction : directions) {
        const auto step = direction.toMap();
        html += QStringLiteral("<li><p><strong>%1</strong><br>%2</p></li>")
            .arg(step.value(QStringLiteral("instruction")).toString().toHtmlEscaped(),
                 step.value(QStringLiteral("description")).toString().toHtmlEscaped());
    }
    html += QStringLiteral("</ol>");

    {
        QPdfWriter pdf(&output);
        pdf.setTitle(title);
        pdf.setCreator(QStringLiteral("osmlin"));
        QTextDocument document;
        document.setHtml(html);
        document.print(&pdf);
    }
    return output.error() == QFileDevice::NoError && output.size() > 0 && output.commit();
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
    m_trackStart = fix;
    emit trackSelectionChanged();
    emit trackChanged();
    emit trackConnectRoutePointsStraightChanged();
    calculate();
    return true;
}

QGeoPositionInfo RoutePlanner::estimateTunnelPosition(qint64 elapsedMs) const
{
    if (!m_guiding || m_rerouting)
        return {};
    return m_progress.estimateInTunnel(m_latestFix, m_latestMeasuredProgress, m_route, elapsedMs);
}

void RoutePlanner::setSimulatedNavigation(bool simulated)
{
    m_simulatedNavigation = simulated;
    if (simulated)
        resetGpsObservation();
}

bool RoutePlanner::isRoutingFixAccurate(const QGeoPositionInfo &fix)
{
    return fix.isValid() && (!fix.hasAttribute(QGeoPositionInfo::HorizontalAccuracy)
        || fix.attribute(QGeoPositionInfo::HorizontalAccuracy) < 50.0);
}

void RoutePlanner::resetGpsObservation()
{
    m_gpsLostTimer.stop();
    m_gpsLost = false;
    m_tunnelEstimated = false;
    m_gpsObservedTime = {};
    m_gpsScheduledTime = {};
}

void RoutePlanner::updatePosition(const QGeoPositionInfo &fix, bool estimated)
{
    if (!estimated && m_waitingForLinkedRouteFix && fix.isValid())
        choosePoint({fix.coordinate().longitude(), fix.coordinate().latitude()});
    if (!fix.isValid())
        return;
    if (m_quickActionRecalculation) {
        if (!estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
            m_latestFix = fix;
        return;
    }
    if (!estimated)
        m_gpsObservedTime = fix.timestamp();
    if (estimated)
        m_tunnelEstimated = true;
    else if (isRoutingFixAccurate(fix))
        m_tunnelEstimated = false;
    if (m_guidancePaused && !estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
        m_latestFix = fix;
    if (!m_guiding)
        return;

    // OsmAndLocationProvider only schedules loss checks and announces recovery
    // for measured fixes with absent accuracy or horizontal accuracy below 50 m.
    const bool accurateForGpsStatus = isRoutingFixAccurate(fix);
    if (!estimated && !m_simulatedNavigation && accurateForGpsStatus) {
        if (m_gpsLost) {
            m_gpsLost = false;
            if (m_latestMeasuredProgress.remaining > 0 && speakGpsStatus() && !voiceMuted()
                && voiceProvider() != QStringLiteral("disabled"))
                announceCommand(tr("GPS signal recovered."), QStringLiteral("location_recovered"));
        }
        m_gpsLostTimer.start();
        m_gpsScheduledTime = fix.timestamp();
    }
    if (!estimated && !m_simulatedNavigation && !accurateForGpsStatus)
        return;
    m_progressFix = fix;
    if (estimated) {
        auto projectedProgress = m_progress;
        m_latestProgress = projectedProgress.advance(fix, m_route, arrivalRadius(), routeRecalculationDistance());
        m_latestProgress.arrived = false;
        m_latestProgress.turnAround = false;
    } else {
        m_latestFix = fix;
        m_latestProgress = m_progress.advance(fix, m_route, arrivalRadius(), routeRecalculationDistance());
        m_latestMeasuredProgress = m_latestProgress;
    }
    const auto &progress = m_latestProgress;
    const auto previousPassedStops = m_passedStops;
    if (!progress.offRoute) {
        if (!estimated)
            setRouteEdge(std::max(m_routeEdge, progress.matchedEdge));
        if (followingTrack()) {
            // Persist measured progress even within the same edge: a long GPX
            // segment may otherwise resume far behind the last position.  An
            // estimated fix must never replace the last measured checkpoint.
            if (!estimated) {
                m_trackRemaining = progress.remaining;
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
        if (m_rerouting) {
            m_rerouting = false;
            m_discardCalculation = true;
        }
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
    } else if (!estimated && !m_rerouting && ((progress.offRoute && offRouteRecalculation())
               || (progress.wrongDirection && wrongDirectionRecalculation()
                   && m_profile != RouteProvider::aircraftProfile))) {
        if (!m_calculationInFlight
            && (!m_rerouteFinished.isValid() || m_rerouteFinished.hasExpired(m_rerouteWait))) {
            const auto location = fix.coordinate();
            m_rerouting = true;
            startCalculation({location.longitude(), location.latitude()});
        }
    }
    const auto guidance = guidanceText(progress);
    if (!estimated)
        m_announcements.observeRouteFollowing(fix.timestamp().toMSecsSinceEpoch(),
            !progress.arrived && !progress.offRoute && !progress.wrongDirection && !m_rerouting);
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
        && m_profile != RouteProvider::aircraftProfile && !m_rerouting
        && !voiceMuted() && voiceProvider() != QStringLiteral("disabled")) {
        m_turnAroundAnnounced = true;
        emit stopSpeaking();
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
    } else if (!estimated && !progress.turnAround) {
        m_turnAroundAnnounced = false;
    }
    if (m_passedStops == previousPassedStops && !progress.arrived && !progress.offRoute
        && !progress.wrongDirection && !progress.turnAround && !m_rerouting) {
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
    QVariantMap navigation;
    if (m_guiding) {
        const bool linkedRoad = progress.offRoute || m_rerouting
            || (m_track.document && m_track.document->creator != QStringLiteral("OsmAndRouterV2"));
        navigation.insert(QStringLiteral("maximumSpeedUseLinkedRoad"), linkedRoad);
        const double maximumSpeed = m_route.maximumSpeedAt(progress.matchedEdge);
        if (!progress.arrived && std::isfinite(maximumSpeed) && maximumSpeed > 0)
            navigation.insert(QStringLiteral("maximumSpeed"), maximumSpeed);
    }
    if (!progress.arrived && progress.spokenStep >= 0) {
        const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
        if (std::isfinite(speed) && speed >= 0)
            navigation.insert(QStringLiteral("speed"), UnitFormatter::speed(speed, speedUnit(), fastProfile()));
        if (progress.offRoute || m_rerouting) {
            navigation.insert(QStringLiteral("turn"), QStringLiteral("OFFR"));
        } else {
            // Route spans correspond to edges of the matched native route.
            // An unnamed current road falls back to the next named road.
            for (const auto &road : m_route.roads) {
                if (progress.matchedEdge >= 0 && road.last > progress.matchedEdge
                    && !road.road.name.trimmed().isEmpty()) {
                    navigation.insert(QStringLiteral("streetName"), road.road.name);
                    break;
                }
            }
            const auto maximumSpeed = m_route.maximumSpeedAt(progress.matchedEdge);
            // Legacy parseSpeed() encodes maxspeed=none as 40 m/s.
            if (maximumSpeed > 0 && maximumSpeed != 40) {
                const bool exceeded = std::isfinite(speed) && speed > maximumSpeed + speedLimitTolerance() / 3.6;
                if (exceeded || alwaysShowSpeedLimit()) {
                    navigation.insert(QStringLiteral("speedLimit"),
                                      UnitFormatter::speedLimit(maximumSpeed, speedUnit(), false));
                    navigation.insert(QStringLiteral("speedLimitText"),
                                      UnitFormatter::speedLimit(maximumSpeed, speedUnit(), true));
                }
                if (exceeded)
                    navigation.insert(QStringLiteral("speedLimitAlert"), QStringLiteral("exceeded"));
                else if (std::isfinite(speed) && speed > maximumSpeed)
                    navigation.insert(QStringLiteral("speedLimitAlert"), QStringLiteral("warning"));
            }
            if (progress.immediateStep >= 0) {
                const auto &step = m_route.steps.at(progress.immediateStep);
                // Android AnnounceTimeDistances.tooFarToDisplayLanes().
                const double limit = step.skipSpeech ? 800 : 1200;
                if (!step.lanes.isEmpty() && progress.nextTurn <= limit) {
                    QVariantList lanes;
                    for (const auto &lane : step.lanes)
                        lanes.append(QVariantMap{{QStringLiteral("turns"), lane.turns},
                                                 {QStringLiteral("instructions"), RouteProvider::laneInstructions(lane)},
                                                 {QStringLiteral("recommended"), lane.recommended}});
                    navigation.insert(QStringLiteral("lanes"), lanes);
                    navigation.insert(QStringLiteral("laneDistance"), formatDistance(progress.nextTurn));
                }
            }
            const auto nextIndex = progress.spokenStep;
            if (nextIndex < m_route.steps.size()) {
                const auto &next = m_route.steps.at(nextIndex);
                navigation.insert(QStringLiteral("turn"), next.turn);
                navigation.insert(QStringLiteral("instruction"), next.instruction);
                navigation.insert(QStringLiteral("turnDistance"), formatDistance(progress.spokenDistance));
            }
            if (progress.followingStep >= 0) {
                const auto &after = m_route.steps.at(progress.followingStep);
                navigation.insert(QStringLiteral("followingTurn"), after.turn);
                navigation.insert(QStringLiteral("followingInstruction"), after.instruction);
                navigation.insert(QStringLiteral("followingDistance"),
                    progress.followingDistance < 0.5 ? tr("<%1").arg(formatDistance(1))
                                                     : formatDistance(progress.followingDistance));
            }
            if (progress.remaining > 20)
                navigation.insert(QStringLiteral("remaining"), formatDistance(progress.remaining));
            if (progress.passedStops < m_route.stopIndices.size()) {
                navigation.insert(QStringLiteral("intermediateDistance"), formatDistance(progress.remainingToStop));
                const auto intermediateSeconds = qRound64(progress.secondsToStop);
                if (intermediateSeconds > 0) {
                    const QLocale locale;
                    const auto eta = QDateTime::currentDateTime().addSecs(intermediateSeconds).time();
                    navigation.insert(QStringLiteral("intermediateArrival"), locale.toString(eta, QLocale::ShortFormat));
                    const int minutes = qMax(1, int(intermediateSeconds / 60));
                    navigation.insert(QStringLiteral("intermediateTimeLeft"), minutes < 60
                        ? tr("%n min", nullptr, minutes)
                        : tr("%1 h %2 min").arg(locale.toString(minutes / 60), locale.toString(minutes % 60)));
                }
            }
            const auto seconds = qRound64(progress.remainingSeconds);
            if (seconds > 0) {
                const QLocale locale;
                const auto eta = QDateTime::currentDateTime().addSecs(seconds).time();
                navigation.insert(QStringLiteral("arrival"), locale.toString(eta, QLocale::ShortFormat));
                const int minutes = qMax(1, int(seconds / 60));
                const auto duration = minutes < 60 ? tr("%n min", nullptr, minutes)
                    : tr("%1 h %2 min").arg(locale.toString(minutes / 60), locale.toString(minutes % 60));
                navigation.insert(QStringLiteral("timeLeft"), duration);
            }
        }
    }
    if (m_navigation != navigation) {
        m_navigation = std::move(navigation);
        emit navigationChanged();
    }
}

void RoutePlanner::repeatDirection()
{
    if (!m_guiding || !m_latestFix.isValid() || m_latestProgress.offRoute
        || voiceMuted() || voiceProvider() == QStringLiteral("disabled"))
        return;
    if (m_turnAroundAnnounced) {
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
        return;
    }
    // A manual repeat uses the profile's default speed for prompt timing.
    announce(m_latestProgress, QGeoPositionInfo(), true);
}







void RoutePlanner::finishReroute(RouteProvider::Route route)
{
    m_rerouting = false;
    if (m_requestedStopOffset != m_passedStops) {
        // The intermediate targets changed during this calculation. Its
        // backoff does not apply to a request for the remaining targets.
        m_rerouteWait = 0;
        m_rerouteFinished.invalidate();
        updatePosition(m_latestFix);
        return;
    }
    if (route.error.isEmpty() && route.points.size() < 2)
        route.error = tr("Empty route calculated.");
    const QString failure = m_requestedStopOffset == m_passedStops ? route.error : QString();
    const auto guidanceGeneration = m_guidanceGeneration;
    const auto calculationGeneration = m_calculationGeneration;
    const auto requestedStopOffset = m_requestedStopOffset;
    // RouteRecalculationHelper spaces repeated location-only requests by 3–120 seconds.
    m_rerouteWait = std::clamp(m_rerouteWait * 3 / 2, 3000, 120000);
    m_rerouteFinished.start();
    if (route.error.isEmpty() && m_requestedStopOffset == m_passedStops) {
        const bool againstMovement = routeAgainstMovement(route, m_latestFix);
        if (againstMovement)
            m_rerouteWait = 3000;
        m_route = std::move(route);
        m_rerouteStopOffset = m_requestedStopOffset;
        m_progress.reset(m_route, m_stops.sliced(std::min(m_rerouteStopOffset, m_stops.size())));
        m_latestProgress = {};
        m_latestMeasuredProgress = {};
        setRouteEdge(-1);
        m_announcements.reset();
        resetRouteWarnings();
        emit stopSpeaking();
        emit routeCalculationSucceeded();
        emit routeChanged();
        m_deviationRepeatAfter = 0;
        if (m_announcements.recalculationDue(m_latestFix.timestamp().toMSecsSinceEpoch(), againstMovement))
            announceRoute(true);
    }
    updatePosition(m_latestFix);
    if (!failure.isEmpty() && m_guiding && m_guidanceGeneration == guidanceGeneration
        && m_calculationGeneration == calculationGeneration
        && m_requestedStopOffset == requestedStopOffset && m_passedStops == requestedStopOffset)
        emit rerouteFailed(failure);
}

void RoutePlanner::setMaps(const QList<QUrl> &maps)
{
    if (m_maps == maps)
        return;
    m_discardRoadLookup = true;
    const bool coverageRemoved = std::any_of(m_maps.cbegin(), m_maps.cend(), [&maps](const auto &oldMap) {
        return !maps.contains(oldMap);
    });
    m_maps = maps;
    emit canAvoidRoadChanged();
    if (coverageRemoved && !m_resumePending && m_profile != RouteProvider::aircraftProfile)
        clear();
}

void RoutePlanner::choosePoint(const QPointF &point)
{
    if (!QGeoCoordinate(point.y(), point.x()).isValid())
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
    if (!QGeoCoordinate(point.y(), point.x()).isValid())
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
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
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
    if (m_state == Failed && !followingTrack())
        setState(PickDestination);
}

bool RoutePlanner::quickActionPoint(const QPointF &point, int action)
{
    if (!QGeoCoordinate(point.y(), point.x()).isValid() || action < 0 || action > 3
        || m_arrivalPending)
        return false;
    if (followingTrack() && !m_destinationSet) {
        if (m_route.points.isEmpty() || m_calculationInFlight)
            return false;
        if ((m_guiding || m_guidancePaused) && !m_latestFix.isValid())
            return false;
        if (action > 1 && point == m_route.points.constLast())
            return false;
        m_end = m_route.points.constLast();
        m_destinationSet = true;
    }
    if (m_guiding || m_guidancePaused) {
        if (!m_destinationSet || !m_latestFix.isValid() || m_calculationInFlight)
            return false;
        const auto remaining = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
        if (action > 1 && (point == m_end || remaining.contains(point)))
            return false;
        m_stops = remaining;
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        if (action == 0) {
            m_start = point;
            if (followingTrack()) {
                m_trackStart = QGeoPositionInfo(QGeoCoordinate(point.y(), point.x()), QDateTime::currentDateTimeUtc());
                m_trackRemaining = -1;
            }
        } else {
            m_start = {m_latestFix.coordinate().longitude(), m_latestFix.coordinate().latitude()};
            if (followingTrack())
                m_trackStart = m_latestFix;
            if (action == 1)
                m_end = point;
            else if (action == 2) {
                m_stops.append(m_end);
                m_end = point;
            } else
                m_stops.prepend(point);
        }
        emit stopsChanged();
        emit nextTargetChanged();
        if (action != 0)
            emit navigationTargetSelected(point);
        saveNavigation();
        m_resuming = true;
        m_quickActionRecalculation = true;
        m_restorePaused = m_guidancePaused;
        calculate();
        return true;
    }
    if (action == 0) {
        if (m_state == Idle) {
            beginFrom(point);
        } else {
            m_start = point;
            if (followingTrack())
                m_trackStart = QGeoPositionInfo(QGeoCoordinate(point.y(), point.x()), QDateTime::currentDateTimeUtc());
            if (m_destinationSet)
                calculate();
            else
                setState(PickDestination);
        }
        return true;
    }
    if (!m_destinationSet && m_state == PickDestination) {
        choosePoint(point);
        emit nextTargetChanged();
        return true;
    }
    if (!m_destinationSet)
        return false; // The map view starts a new route using the current location.
    if (action == 1) {
        m_end = point;
        emit navigationTargetSelected(point);
        emit nextTargetChanged();
        if (m_state != PickStart)
            calculate();
        return true;
    }
    if (m_state == PickStart) {
        if (point == m_end || m_stops.contains(point))
            return false;
        if (action == 2) {
            m_stops.append(m_end);
            m_end = point;
        } else {
            m_stops.prepend(point);
        }
        emit stopsChanged();
        emit nextTargetChanged();
        emit navigationTargetSelected(point);
        return true;
    }
    if (followingTrack() || publicTransport()) {
        if (point == m_end || m_stops.contains(point))
            return false;
        if (action == 2) {
            m_stops.append(m_end);
            m_end = point;
        } else
            m_stops.prepend(point);
        emit stopsChanged();
        emit navigationTargetSelected(point);
        calculate();
        return true;
    }
    return insertStop(point, action == 2 ? 2 : 0);
}

bool RoutePlanner::quickActionRemoveNext()
{
    if (m_state != Ready || !hasDestination())
        return false;
    const auto index = (m_guiding || m_guidancePaused) ? m_passedStops : 0;
    if (index >= m_stops.size()) {
        if (m_guiding)
            pauseGuidance();
        setArrivalPending(true);
        return true;
    }
    if ((m_guiding || m_guidancePaused) && (!m_latestFix.isValid() || m_calculationInFlight))
        return false;
    m_stops.removeAt(index);
    emit stopsChanged();
    if (m_guiding || m_guidancePaused) {
        m_stops = m_stops.sliced(std::min(m_passedStops, m_stops.size()));
        m_passedStops = 0;
        m_rerouteStopOffset = 0;
        m_start = {m_latestFix.coordinate().longitude(), m_latestFix.coordinate().latitude()};
        if (followingTrack())
            m_trackStart = m_latestFix;
        saveNavigation();
        m_resuming = true;
        m_quickActionRecalculation = true;
        m_restorePaused = m_guidancePaused;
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
        || followingTrack() || publicTransport() || !QGeoCoordinate(point.y(), point.x()).isValid())
        return false;
    m_stopEdit.replaceEndpoint(point, start, name, address);
    emit draftEndpointsChanged();
    return true;
}

QGeoCoordinate RoutePlanner::draftStart() const
{
    return m_stopEdit.start() ? QGeoCoordinate(m_stopEdit.start()->y(), m_stopEdit.start()->x()) : QGeoCoordinate{};
}

QGeoCoordinate RoutePlanner::draftDestination() const
{
    return m_stopEdit.active() && m_stopEdit.destinationSet()
        ? QGeoCoordinate(m_stopEdit.end().y(), m_stopEdit.end().x()) : QGeoCoordinate{};
}

void RoutePlanner::clear()
{
    if (m_stopEdit.active())
        cancelStopEdit();
    stopGuidance();
    m_discardCalculation = true;
    m_recalculate = false;
    m_destinationSet = false;
    m_waitingForLinkedRouteFix = false;
    if (followingTrack()) {
        m_track = {};
        m_trackFile.clear();
        m_trackStart = {};
        m_trackRemaining = -1;
        emit trackSelectionChanged();
        emit trackChanged();
    }
    if (!m_stops.isEmpty()) {
        m_stops.clear();
        emit stopsChanged();
    }
    m_route = {};
    setState(Idle);
    emit routeChanged();
    emit nextTargetChanged();
}

void RoutePlanner::reverse()
{
    if (m_state != Ready || m_guiding || m_guidancePaused)
        return;
    if (followingTrack()) {
        if (m_destinationSet) {
            const auto endpoints = ordinaryTrackEndpoints(m_track);
            if (endpoints) {
                const auto &oldEnd = m_track.reverse ? endpoints->first : endpoints->second;
                const auto &newEnd = m_track.reverse ? endpoints->second : endpoints->first;
                if (OsmAnd::Utilities::distance(m_end.x(), m_end.y(), oldEnd.x(), oldEnd.y()) < 10.0) {
                    m_end = newEnd;
                    emit nextTargetChanged();
                }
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
    if (!m_resuming)
        stopGuidance();
    if (m_quickActionRecalculation && !m_navigation.isEmpty()) {
        m_navigation.clear();
        emit navigationChanged();
    }
    m_route = {};
    m_routeChoices.clear();
    setState(Calculating);
    emit routeChanged();
    // Keep at most one legacy planner running, even if the request changed.
    m_recalculate = m_calculationInFlight;
    if (m_recalculate)
        return;
    startCalculation(m_start);
}

void RoutePlanner::startCalculation(const QPointF &start)
{
    ++m_calculationGeneration;
    m_discardCalculation = false;
    m_calculationInFlight = true;
    auto options = optionsForProfile(m_profile);
    m_requestedStopOffset = m_rerouting ? m_passedStops : 0;
    if (followingTrack()) {
        const RouteProvider::TrackApproach approach{m_rerouting ? m_latestFix : m_trackStart,
                                                    (m_rerouting || m_resuming) ? m_trackRemaining : -1,
                                                    m_trackFromBeginning, m_trackRouteConnections};
        if (m_destinationSet)
            m_worker.setFuture(QtConcurrent::run(RouteProvider::followTrackWithTargets, m_track, m_maps, m_profile,
                                                 approach, std::move(options), m_end,
                                                 m_stops.sliced(m_requestedStopOffset)));
        else
            m_worker.setFuture(QtConcurrent::run(RouteProvider::followTrack, m_track, m_maps, m_profile,
                                                 approach, std::move(options)));
        return;
    }
    auto stops = publicTransport() ? QList<QPointF>() : m_stops.sliced(m_requestedStopOffset);
    auto walkingOptions = publicTransport() ? optionsForProfile(QStringLiteral("pedestrian")) : RouteProvider::Options();
    m_worker.setFuture(QtConcurrent::run(RouteProvider::calculate, m_maps, start, m_end, m_profile,
                                         std::move(stops), std::move(options), std::move(walkingOptions)));
}

void RoutePlanner::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}
