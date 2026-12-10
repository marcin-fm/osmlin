#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>

#include "RoutePlanner.h"
#include "desktop/GeoLink.h"
#include "RouteProjection.h"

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
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

namespace {
constexpr int routeEventWarnings = RoutePlanner::RouteRecalculation | RoutePlanner::RouteDeviation;
constexpr int defaultSpokenWarnings = RoutePlanner::TrafficWarnings | routeEventWarnings;
constexpr double arrivalDistanceFactors[] = {1.5, 1.0, 0.5, 0.25};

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

QString speakableExit(QString ref)
{
    ref.replace(u'-', u' ');
    ref.replace(u':', u' ');
    for (qsizetype i = ref.size() - 1; i > 0; --i)
        if (ref.at(i).isLetter() && ref.at(i - 1).isDigit())
            ref.insert(i, u' ');
    return ref;
}

double stopDistance(const QGeoCoordinate &from, const QGeoCoordinate &to)
{
    return std::nearbyint(OsmAnd::Utilities::distance(
        from.longitude(), from.latitude(), to.longitude(), to.latitude()));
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

QString formatDuration(double seconds)
{
    const QLocale locale;
    const int minutes = qMax(1, qRound(seconds / 60));
    return minutes < 60 ? RoutePlanner::tr("%n min", nullptr, minutes)
        : RoutePlanner::tr("%1 h %2 min").arg(locale.toString(minutes / 60), locale.toString(minutes % 60));
}

QString onlineDefaultUrl(const QString &provider)
{
    if (provider == QLatin1String("osrm")) return QStringLiteral("https://router.project-osrm.org/route/v1/");
    if (provider == QLatin1String("graphhopper")) return QStringLiteral("https://graphhopper.com/api/1/route");
    if (provider == QLatin1String("ors")) return QStringLiteral("https://api.openrouteservice.org/v2/directions/");
    return {};
}

QString onlineDefaultVehicle(const QString &provider)
{
    return provider == QLatin1String("ors") ? QStringLiteral("driving-car") : QStringLiteral("car");
}

QString onlineSetting(const QSettings *settings, const QString &provider, const QString &name, const QString &profile)
{
    const auto instance = settings ? settings->value(QStringLiteral("routing/onlineSelected/") + provider + u'/' + profile).toString() : QString();
    if (!instance.isEmpty())
        return QStringLiteral("routing/onlineInstances/") + instance + u'/' + name;
    if (provider == QLatin1String("osrm") && (name == QLatin1String("Url") || name == QLatin1String("Vehicle")))
        return QStringLiteral("routing/osrm") + name + u'/' + profile;
    return QStringLiteral("routing/online/") + provider + u'/' + name + u'/' + profile;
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
    for (const auto &value : m_applicationProfiles->profiles()) {
        const auto row = value.toMap();
        const auto id = row.value(QStringLiteral("id")).toString();
        const auto router = m_applicationProfiles->routingProfileFor(id);
        if (id == QLatin1String("default") || !row.value(QStringLiteral("available")).toBool()
            || !RouteProvider::supportsProfile(router))
            continue;
        result.append(QVariantMap{{QStringLiteral("id"), id},
                                  {QStringLiteral("name"), row.value(QStringLiteral("label"))},
                                  {QStringLiteral("routingProfile"), router}});
    }
    return result;
}

void RoutePlanner::reconcileApplicationRoutingProfile(const QString &preferred)
{
    const auto rows = applicationRoutingProfiles();
    const auto usable = [this](const QVariantMap &row) {
        return !(followingTrack() && row.value(QStringLiteral("routingProfile")).toString() == RouteProvider::transitProfile);
    };
    const auto select = [this, &rows, &usable](const QString &id) {
        for (const auto &value : rows) {
            const auto row = value.toMap();
            if (row.value(QStringLiteral("id")).toString() == id && usable(row)) {
                setSelectedApplicationProfile(id);
                return true;
            }
        }
        return false;
    };
    if (select(preferred))
        return;
    if (m_applicationProfiles && select(m_applicationProfiles->active()))
        return;
    for (const auto &value : rows) {
        const auto row = value.toMap();
        if (usable(row) && select(row.value(QStringLiteral("id")).toString()))
            return;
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
    emit autoFollowDelayChanged();
    emit routingOptionsChanged();
    emit avoidedRoadsChanged();
    emit voiceMutedChanged();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
    emit speakStreetNamesChanged();
    emit speakExitNumbersChanged();
    emit turnByTurnDirectionsChanged();
    emit keepInformingChanged();
    emit speakGpsStatusChanged();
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

const QList<RouteProvider::Parameter> &RoutePlanner::availableParameters() const
{
    auto options = m_availableParameters.constFind(m_profile);
    if (options == m_availableParameters.cend())
        options = m_availableParameters.insert(m_profile, RouteProvider::availableParameters(m_profile));
    return options.value();
}

RouteProvider::Options RoutePlanner::optionsForProfile(const QString &profile) const
{
    auto options = m_routingOptions.value(profile);
    const auto provider = m_settings ? m_settings->value(QStringLiteral("routing/provider/") + profile).toString() : QString();
    if (provider == QLatin1String("osrm") || provider == QLatin1String("graphhopper")
        || provider == QLatin1String("ors") || provider == QLatin1String("gpx")) {
        options.onlineRouting = true;
        options.onlineProvider = provider;
        options.onlineUrl = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Url"), profile), onlineDefaultUrl(provider)).toString();
        options.onlineVehicle = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), profile), onlineDefaultVehicle(provider)).toString();
        options.onlineApiKey = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("ApiKey"), profile)).toString();
        options.onlineGpxApproximate = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Approximate"), profile), false).toBool();
        options.onlineGpxApproximationProfile = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("ApproximationProfile"), profile)).toString();
        options.onlineGpxTimestamps = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Timestamps"), profile), false).toBool();
        options.onlineGpxFallback = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Fallback"), profile), false).toBool();
    }
    return options;
}

QString RoutePlanner::routingProvider() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/provider/") + m_profile,
                                          QStringLiteral("offline")).toString() : QStringLiteral("offline");
}

QStringList RoutePlanner::onlineRoutingInstances() const
{
    if (!m_settings || routingProvider() == QLatin1String("offline"))
        return {};
    return m_settings->value(QStringLiteral("routing/onlineIds/") + routingProvider()).toStringList();
}

QString RoutePlanner::onlineRoutingInstance() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/onlineSelected/") + routingProvider() + u'/' + m_profile).toString() : QString();
}

void RoutePlanner::setOnlineRoutingInstance(const QString &id)
{
    if (m_guiding || m_guidancePaused || !m_settings || (!id.isEmpty() && !onlineRoutingInstances().contains(id)) || id == onlineRoutingInstance())
        return;
    m_settings->setValue(QStringLiteral("routing/onlineSelected/") + routingProvider() + u'/' + m_profile, id);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::addOnlineRoutingInstance()
{
    if (m_guiding || m_guidancePaused || !m_settings || routingProvider() == QLatin1String("offline"))
        return;
    auto ids = onlineRoutingInstances();
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ids.append(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + routingProvider(), ids);
    setOnlineRoutingInstance(id);
}

QString RoutePlanner::onlineRoutingInstanceName() const
{
    return onlineRoutingNameForInstance(onlineRoutingInstance());
}

QString RoutePlanner::onlineRoutingNameForInstance(const QString &id) const
{
    return m_settings && !id.isEmpty() ? m_settings->value(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), id).toString() : QString();
}

void RoutePlanner::setOnlineRoutingInstanceName(const QString &name)
{
    const auto id = onlineRoutingInstance();
    if (m_guiding || m_guidancePaused || !m_settings || id.isEmpty() || name.trimmed().isEmpty())
        return;
    m_settings->setValue(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), name.trimmed());
    emit routingOptionsChanged();
}

void RoutePlanner::removeOnlineRoutingInstance()
{
    const auto id = onlineRoutingInstance();
    if (m_guiding || m_guidancePaused || !m_settings || id.isEmpty())
        return;
    auto ids = onlineRoutingInstances();
    ids.removeAll(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + routingProvider(), ids);
    // Other profiles using this instance fall back to their preserved default.
    m_settings->beginGroup(QStringLiteral("routing/onlineSelected/") + routingProvider());
    for (const auto &profile : m_settings->childKeys())
        if (m_settings->value(profile).toString() == id)
            m_settings->remove(profile);
    m_settings->endGroup();
    m_settings->remove(QStringLiteral("routing/onlineInstances/") + id);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::setRoutingProvider(const QString &provider)
{
    if (m_guiding || m_guidancePaused || !m_settings || (provider != QStringLiteral("offline") && provider != QStringLiteral("osrm")
        && provider != QStringLiteral("graphhopper") && provider != QStringLiteral("ors") && provider != QStringLiteral("gpx"))
        || provider == routingProvider())
        return;
    m_settings->setValue(QStringLiteral("routing/provider/") + m_profile, provider);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QString RoutePlanner::onlineRoutingUrl() const
{
    const auto provider = routingProvider();
    return m_settings ? m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Url"), m_profile),
        onlineDefaultUrl(provider)).toString() : QString();
}

void RoutePlanner::setOnlineRoutingUrl(const QString &url)
{
    if (m_guiding || m_guidancePaused || !m_settings || url == onlineRoutingUrl())
        return;
    m_settings->setValue(onlineSetting(m_settings, routingProvider(), QStringLiteral("Url"), m_profile), url.trimmed());
    emit routingOptionsChanged();
    if (routingProvider() != QStringLiteral("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingVehicle() const
{
    const auto provider = routingProvider();
    return m_settings ? m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), m_profile),
                                           onlineDefaultVehicle(provider)).toString() : QStringLiteral("car");
}

void RoutePlanner::setOnlineRoutingVehicle(const QString &vehicle)
{
    const auto provider = routingProvider();
    const QStringList vehicles = provider == QLatin1String("ors")
        ? QStringList{"driving-car", "driving-hgv", "cycling-regular", "cycling-road", "cycling-mountain", "cycling-electric", "foot-walking", "foot-hiking", "wheelchair"}
        : provider == QLatin1String("graphhopper")
            ? QStringList{"car", "bike", "foot", "hike", "mtb", "racingbike", "scooter", "truck", "small_truck"}
            : QStringList{"car", "bike", "foot"};
    if (m_guiding || m_guidancePaused || !m_settings || !vehicles.contains(vehicle) || vehicle == onlineRoutingVehicle())
        return;
    m_settings->setValue(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), m_profile), vehicle);
    emit routingOptionsChanged();
    if (provider != QStringLiteral("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingApiKey() const
{
    return m_settings ? m_settings->value(onlineSetting(m_settings, routingProvider(), QStringLiteral("ApiKey"), m_profile)).toString() : QString();
}

void RoutePlanner::setOnlineRoutingApiKey(const QString &key)
{
    if (m_guiding || m_guidancePaused || !m_settings || key == onlineRoutingApiKey())
        return;
    m_settings->setValue(onlineSetting(m_settings, routingProvider(), QStringLiteral("ApiKey"), m_profile), key.trimmed());
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

#define GPX_SETTING(Name, Field) \
bool RoutePlanner::onlineGpx##Name() const { \
    return m_settings && m_settings->value(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral(Field), m_profile), false).toBool(); \
} \
void RoutePlanner::setOnlineGpx##Name(bool value) { \
    if (m_guiding || m_guidancePaused || !m_settings || onlineGpx##Name() == value) return; \
    m_settings->setValue(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral(Field), m_profile), value); \
    emit routingOptionsChanged(); \
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed)) calculate(); \
}
GPX_SETTING(Approximate, "Approximate")
GPX_SETTING(Timestamps, "Timestamps")
GPX_SETTING(Fallback, "Fallback")
#undef GPX_SETTING

QString RoutePlanner::onlineGpxApproximationProfile() const
{
    return m_settings ? m_settings->value(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), m_profile)).toString() : QString();
}

void RoutePlanner::setOnlineGpxApproximationProfile(const QString &value)
{
    if (m_guiding || m_guidancePaused || !m_settings || value == onlineGpxApproximationProfile())
        return;
    m_settings->setValue(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), m_profile), value);
    emit routingOptionsChanged();
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QVariantList RoutePlanner::routeAlternatives() const
{
    QVariantList choices;
    for (const auto &route : m_routeChoices)
        choices.append(QVariantMap{{QStringLiteral("label"), tr("%1 km · %2").arg(
            QLocale().toString(route.distance / 1000, 'f', 1), formatDuration(route.duration))}});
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

RoutePlanner::CalculationMethod RoutePlanner::calculationMethod() const
{
    return static_cast<CalculationMethod>(optionsForProfile(m_profile).calculationMethod);
}

void RoutePlanner::setCalculationMethod(CalculationMethod method)
{
    if (m_guiding || m_guidancePaused || !supportsFastRouting() || method < Automatic || method > FastOnly
        || method == calculationMethod())
        return;
    m_routingOptions[m_profile].calculationMethod = static_cast<RouteProvider::CalculationMethod>(method);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/calculationMethod/") + m_profile, int(method));
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

bool RoutePlanner::considerTemporaryLimitations() const
{
    return optionsForProfile(m_profile).considerTemporaryLimitations;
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
    m_snapToRoad.insert(m_profile, enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/snapToRoad/") + m_profile, enabled);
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

void RoutePlanner::setConsiderTemporaryLimitations(bool enabled)
{
    if (m_guiding || m_guidancePaused || !usesOfflineRouter() || enabled == considerTemporaryLimitations())
        return;
    m_routingOptions[m_profile].considerTemporaryLimitations = enabled;
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/considerTemporaryLimitations/") + m_profile, enabled);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QVariantList RoutePlanner::routingOptions() const
{
    const auto saved = optionsForProfile(m_profile);
    const auto &parameters = availableParameters();
    QSet<QString> shownGroups;
    QVariantList result;
    for (const auto &parameter : parameters) {
        QVariantMap row{{QStringLiteral("id"), parameter.id}, {QStringLiteral("name"), parameter.name}};
        if (parameter.dimensionDefault) {
            row.insert(QStringLiteral("kind"), QStringLiteral("dimension"));
            row.insert(QStringLiteral("value"), saved.dimensions.value(parameter.id, *parameter.dimensionDefault));
            row.insert(QStringLiteral("unit"), parameter.id == QLatin1String("weight") ? tr("t") : tr("m"));
        } else if (!parameter.choices.isEmpty()) {
            row.insert(QStringLiteral("kind"), QStringLiteral("choice"));
            const auto selection = saved.numericChoices.value(parameter.id);
            int current = -1;
            int defaultIndex = -1;
            QVariantList choices;
            for (const auto &choice : parameter.choices) {
                if (choice.id == parameter.defaultChoice)
                    defaultIndex = choices.size();
                if (choice.id == selection)
                    current = choices.size();
                choices.append(QVariantMap{{QStringLiteral("id"), choice.id},
                                           {QStringLiteral("name"), choice.name}});
            }
            row.insert(QStringLiteral("choices"), choices);
            row.insert(QStringLiteral("current"), current < 0 ? defaultIndex : current);
        } else if (parameter.group.isEmpty()) {
            row.insert(QStringLiteral("kind"), QStringLiteral("switch"));
            row.insert(QStringLiteral("enabled"), saved.switches.value(parameter.id, parameter.enabledByDefault));
            if (parameter.id == QLatin1String("short_way"))
                row.insert(QStringLiteral("name"),
                    m_profile == QLatin1String("car") ? tr("Fuel-efficient way") : tr("Short way"));
        } else {
            if (shownGroups.contains(parameter.group))
                continue;
            shownGroups.insert(parameter.group);
            row.insert(QStringLiteral("id"), parameter.group);
            row.insert(QStringLiteral("kind"), QStringLiteral("choice"));
            row.insert(QStringLiteral("name"), parameter.group == QLatin1String("driving_style")
                ? tr("Riding style") : tr("Elevation fluctuation"));
            QVariantList choices;
            int current = -1;
            const auto selection = saved.groups.value(parameter.group);
            for (const auto &choice : parameters) {
                if (choice.group != parameter.group)
                    continue;
                const bool enabled = selection.isEmpty()
                    ? saved.switches.value(choice.id, choice.enabledByDefault) : selection == choice.id;
                if (current < 0 && enabled)
                    current = choices.size();
                choices.append(QVariantMap{{QStringLiteral("id"), choice.id},
                                           {QStringLiteral("name"), choice.name}});
            }
            row.insert(QStringLiteral("choices"), choices);
            row.insert(QStringLiteral("current"), current);
        }
        result.append(row);
    }
    return result;
}

QVariantList RoutePlanner::avoidedRoads() const
{
    QVariantList rows;
    const auto options = m_routingOptions.constFind(m_profile);
    if (options == m_routingOptions.cend())
        return rows;
    for (const auto &road : options->avoidedRoads) {
        rows.append(QVariantMap{
            {QStringLiteral("name"), road.name.isEmpty() ? tr("Unnamed road") : road.name},
            {QStringLiteral("location"), road.location}
        });
    }
    return rows;
}

bool RoutePlanner::canAvoidRoad() const
{
    return !m_maps.isEmpty() && !m_guiding && !m_guidancePaused && !m_roadLookupPending && usesOfflineRouter();
}

void RoutePlanner::avoidRoad(const QPointF &point, double routeSearchRadius)
{
    if (m_changingAvoidedRoads || m_completingRoadLookup || !canAvoidRoad()
        || !QGeoCoordinate(point.y(), point.x()).isValid())
        return;
    if (const auto road = RouteProvider::roadOnRoute(m_route, point, routeSearchRadius)) {
        addAvoidedRoad(*road);
        return;
    }
    m_discardRoadLookup = false;
    m_roadLookupPending = true;
    emit canAvoidRoadChanged();
    m_roadLookup.setFuture(QtConcurrent::run(RouteProvider::nearbyRoad, m_maps, point, m_profile));
}

void RoutePlanner::addAvoidedRoad(const RouteProvider::Road &road)
{
    if (m_changingAvoidedRoads)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto &roads = m_routingOptions[m_profile].avoidedRoads;
    if (std::any_of(roads.cbegin(), roads.cend(), [&road](const auto &item) { return item.id == road.id; })) {
        emit roadAvoidanceFailed(tr("This road is already avoided for this profile."));
        return;
    }
    roads.append(road);
    saveAvoidedRoads();
}

void RoutePlanner::removeAvoidedRoad(int index)
{
    if (m_changingAvoidedRoads || m_completingRoadLookup)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto options = m_routingOptions.find(m_profile);
    if (m_guiding || m_guidancePaused || options == m_routingOptions.end() || index < 0 || index >= options->avoidedRoads.size())
        return;
    options->avoidedRoads.removeAt(index);
    saveAvoidedRoads();
}

void RoutePlanner::saveAvoidedRoads()
{
    if (m_settings) {
        QVariantList rows;
        for (const auto &road : std::as_const(m_routingOptions[m_profile].avoidedRoads)) {
            rows.append(QVariantMap{
                {QStringLiteral("id"), road.id},
                {QStringLiteral("location"), road.location},
                {QStringLiteral("name"), road.name}
            });
        }
        m_settings->setValue(QStringLiteral("routing/avoidedRoads/") + m_profile, rows);
    }
    emit avoidedRoadsChanged();
    if (m_state == Ready || m_state == Failed || m_state == Calculating)
        calculate();
}

QJsonArray RoutePlanner::avoidedRoadsForBackup() const
{
    QJsonArray result;
    for (auto it = m_routingOptions.cbegin(); it != m_routingOptions.cend(); ++it) {
        for (const auto &road : it->avoidedRoads)
            result.append(QJsonObject{{"latitude", road.location.y()}, {"longitude", road.location.x()},
                                      {"name", road.name}, {"appModeKey", it.key()}, {"roadId", road.id}});
    }
    return result;
}

bool RoutePlanner::planAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error,
                                    AvoidedRoadsPlan &plan) const
{
    if (QThread::currentThread() != thread()) {
        error = tr("Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (!m_settings || m_guiding || m_guidancePaused || m_roadLookupPending || m_completingRoadLookup) {
        error = tr("Avoided roads cannot be restored while navigation or a road lookup is active, or settings are unavailable.");
        return false;
    }
    QSet<QString> seen;
    for (const auto &value : items) {
        const auto row = value.toObject();
        const auto lat = row.value("latitude"), lon = row.value("longitude"), idValue = row.value("roadId");
        const auto mode = row.value("appModeKey"), name = row.value("name"), direction = row.value("direction");
        const auto id = idValue.toInteger(std::numeric_limits<qint64>::min());
        if (!value.isObject() || !lat.isDouble() || !lon.isDouble() || !idValue.isDouble()
            || id == std::numeric_limits<qint64>::min() || idValue.toDouble() != double(id)
            || !mode.isString() || mode.toString().isEmpty() || !name.isString()
            || (!direction.isUndefined() && !direction.isDouble())
            || !QGeoCoordinate(lat.toDouble(), lon.toDouble()).isValid()) {
            error = tr("The backup contains an invalid avoided road.");
            return false;
        }
        const auto profile = mode.toString();
        if (!RouteProvider::usesOfflineRouter(profile) || profile.contains(u'/')) {
            unsupported.append(tr("avoided roads profile: %1").arg(profile));
            continue;
        }
        if (!direction.isUndefined()) {
            unsupported.append(tr("directional avoided roads"));
            continue;
        }
        static const QSet<QString> supportedFields{QStringLiteral("latitude"), QStringLiteral("longitude"),
            QStringLiteral("roadId"), QStringLiteral("name"), QStringLiteral("appModeKey"), QStringLiteral("direction")};
        for (auto field = row.constBegin(); field != row.constEnd(); ++field) {
            if (!supportedFields.contains(field.key()))
                unsupported.append(tr("avoided roads field: %1").arg(field.key()));
        }
        const auto key = profile + u':' + QString::number(id);
        const auto existing = m_routingOptions.value(profile).avoidedRoads;
        if (seen.contains(key) || std::any_of(existing.cbegin(), existing.cend(), [id](const auto &road) { return road.id == id; })) {
            error = tr("The backup contains an avoided road that conflicts with an existing road.");
            return false;
        }
        seen.insert(key);
        plan.additions[profile].append({id, QPointF(lon.toDouble(), lat.toDouble()), name.toString()});
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it) {
        auto roads = m_routingOptions.value(it.key()).avoidedRoads;
        roads.append(it.value());
        QVariantList rows;
        for (const auto &road : std::as_const(roads))
            rows.append(QVariantMap{{"id", road.id}, {"location", road.location}, {"name", road.name}});
        const auto key = QStringLiteral("routing/avoidedRoads/") + it.key();
        if (m_settings->contains(key))
            plan.originals.insert(key, m_settings->value(key));
        else
            plan.absent.insert(key);
        plan.updates.insert(key, rows);
    }
    return true;
}

bool RoutePlanner::restoreAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error)
{
    if (QThread::currentThread() != thread()) {
        error = tr("Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (m_changingAvoidedRoads) {
        error = tr("Avoided roads are already being changed.");
        return false;
    }
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    AvoidedRoadsPlan plan;
    if (!planAvoidedRoads(items, unsupported, error, plan))
        return false;
    for (auto it = plan.updates.cbegin(); it != plan.updates.cend(); ++it)
        m_settings->setValue(it.key(), it.value());
    m_settings->sync();
    if (m_settings->status() != QSettings::NoError) {
        for (auto it = plan.originals.cbegin(); it != plan.originals.cend(); ++it)
            m_settings->setValue(it.key(), it.value());
        for (const auto &key : std::as_const(plan.absent))
            m_settings->remove(key);
        m_settings->sync();
        error = tr("Could not save avoided roads; restart and check the settings.");
        return false;
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it)
        m_routingOptions[it.key()].avoidedRoads.append(it.value());
    if (!plan.additions.isEmpty()) {
        emit avoidedRoadsChanged();
        if (m_state == Ready || m_state == Failed || m_state == Calculating)
            calculate();
    }
    return true;
}

void RoutePlanner::setRoutingSwitch(const QString &id, bool enabled)
{
    if (m_guiding || m_guidancePaused)
        return;
    const auto &options = availableParameters();
    const auto option = std::find_if(options.cbegin(), options.cend(),
        [&id](const auto &entry) {
            return entry.id == id && entry.group.isEmpty() && !entry.dimensionDefault && entry.choices.isEmpty();
        });
    if (option == options.cend())
        return;
    auto &overrides = m_routingOptions[m_profile].switches;
    if (enabled == overrides.value(id, option->enabledByDefault))
        return;

    if (enabled == option->enabledByDefault)
        overrides.remove(id);
    else
        overrides.insert(id, enabled);
    routingOptionChanged(QStringLiteral("switches"), id,
                         enabled == option->enabledByDefault ? QVariant() : QVariant(enabled));
}

void RoutePlanner::setRoutingChoice(const QString &group, const QString &id)
{
    if (m_guiding || m_guidancePaused || group.isEmpty())
        return;
    const auto &parameters = availableParameters();
    const auto numeric = std::find_if(parameters.cbegin(), parameters.cend(), [&group](const auto &entry) {
        return entry.id == group && !entry.choices.isEmpty();
    });
    if (numeric != parameters.cend()) {
        const auto valid = std::any_of(numeric->choices.cbegin(), numeric->choices.cend(),
                                      [&id](const auto &choice) { return choice.id == id; });
        if (!valid)
            return;
        auto &values = m_routingOptions[m_profile].numericChoices;
        const bool useDefault = id == numeric->defaultChoice;
        if (useDefault) {
            if (!values.remove(group))
                return;
        } else {
            if (values.value(group) == id)
                return;
            values.insert(group, id);
        }
        routingOptionChanged(QStringLiteral("numericChoices"), group, useDefault ? QVariant() : QVariant(id));
        return;
    }
    const auto option = std::find_if(parameters.cbegin(), parameters.cend(),
        [&group, &id](const auto &entry) { return entry.group == group && entry.id == id; });
    if (option == parameters.cend())
        return;
    auto &options = m_routingOptions[m_profile];
    auto &groups = options.groups;
    const auto saved = groups.value(group);
    bool clearedSwitches = false;
    for (const auto &parameter : parameters) {
        if (parameter.group == group && options.switches.remove(parameter.id)) {
            clearedSwitches = true;
            if (m_settings)
                m_settings->remove(QStringLiteral("routing/switches/%1/%2").arg(m_profile, parameter.id));
        }
    }
    if (!clearedSwitches && (saved == id || (saved.isEmpty() && option->enabledByDefault)))
        return;
    if (option->enabledByDefault)
        groups.remove(group);
    else
        groups.insert(group, id);
    routingOptionChanged(QStringLiteral("groups"), group, groups.value(group).isEmpty() ? QVariant() : QVariant(id));
}

void RoutePlanner::setRoutingDimension(const QString &id, double value)
{
    if (m_guiding || m_guidancePaused || !std::isfinite(value) || value < 0)
        return;
    const auto &parameters = availableParameters();
    const auto option = std::find_if(parameters.cbegin(), parameters.cend(),
        [&id](const auto &entry) { return entry.id == id && entry.dimensionDefault.has_value(); });
    if (option == parameters.cend())
        return;
    const auto defaultValue = *option->dimensionDefault;
    auto &dimensions = m_routingOptions[m_profile].dimensions;
    if (dimensions.value(id, defaultValue) == value)
        return;
    if (value == defaultValue)
        dimensions.remove(id);
    else
        dimensions.insert(id, value);
    routingOptionChanged(QStringLiteral("dimensions"), id, value == defaultValue ? QVariant() : QVariant(value));
}

void RoutePlanner::routingOptionChanged(const QString &category, const QString &id, const QVariant &override)
{
    if (m_settings) {
        const auto key = QStringLiteral("routing/") + category + QLatin1Char('/') + m_profile + QLatin1Char('/') + id;
        if (override.isValid())
            m_settings->setValue(key, override);
        else
            m_settings->remove(key);
    }
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QString RoutePlanner::summary() const
{
    if (const auto *itinerary = transitItinerary())
        return tr("%1 · %2 walking · %n transfer(s)", nullptr, itinerary->transfers)
            .arg(formatDuration(itinerary->duration), formatDistance(itinerary->walkingDistance));
    if (m_route.points.isEmpty())
        return {};
    return tr("%1 · %2").arg(formatDistance(m_route.distance), formatDuration(m_route.duration));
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
            ? tr("%n sec", nullptr, qRound(duration)) : formatDuration(duration);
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

bool RoutePlanner::publicTransport() const
{
    return m_profile == RouteProvider::transitProfile;
}

QVariantList RoutePlanner::transitChoices() const
{
    QVariantList choices;
    for (const auto &itinerary : m_route.transit) {
        QStringList lines;
        QStringList intervals;
        for (const auto &leg : itinerary.legs) {
            if (!leg.walking()) {
                lines.append(leg.line.isEmpty() ? tr("Transit") : leg.line);
                if (!leg.interval.trimmed().isEmpty())
                    intervals.append(leg.line.isEmpty() ? leg.interval : tr("%1: %2").arg(leg.line, leg.interval));
            }
        }
        auto title = tr("%1 · %2 · %3 walking · %n transfer(s)", nullptr, itinerary.transfers)
                         .arg(lines.join(QStringLiteral(" → ")), formatDuration(itinerary.duration),
                              formatDistance(itinerary.walkingDistance));
        if (!intervals.isEmpty())
            title += tr(" · Interval: %1").arg(intervals.join(QStringLiteral(", ")));
        choices.append(QVariantMap{
            {QStringLiteral("title"), title},
            {QStringLiteral("intervals"), intervals.join(QStringLiteral(", "))},
            {QStringLiteral("transfers"), itinerary.transfers},
            {QStringLiteral("duration"), itinerary.duration},
            {QStringLiteral("walkingDistance"), itinerary.walkingDistance}
        });
    }
    return choices;
}

QVariantList RoutePlanner::transitLegs() const
{
    QVariantList legs;
    const auto *itinerary = transitItinerary();
    if (!itinerary)
        return legs;
    for (const auto &leg : itinerary->legs) {
        QString title;
        QString description;
        QVariantList stops;
        for (qsizetype i = 0; i < leg.stopLocations.size(); ++i) {
            stops.append(QVariantMap{
                {QStringLiteral("name"), i < leg.stopNames.size() ? leg.stopNames.at(i) : QString()},
                {QStringLiteral("location"), leg.stopLocations.at(i)}
            });
        }
        if (leg.walking()) {
            title = leg.to.isEmpty() ? tr("Walk to destination") : tr("Walk to %1").arg(leg.to);
            description = leg.estimated
                ? tr("%1 · %2 · estimated").arg(formatDistance(leg.distance), formatDuration(leg.duration))
                : tr("%1 · %2").arg(formatDistance(leg.distance), formatDuration(leg.duration));
        } else {
            QString vehicle = tr("Transit");
            if (leg.type == QLatin1String("bus") || leg.type == QLatin1String("trolleybus"))
                vehicle = tr("Bus");
            else if (leg.type == QLatin1String("tram"))
                vehicle = tr("Tram");
            else if (leg.type == QLatin1String("train") || leg.type == QLatin1String("light_rail"))
                vehicle = tr("Train");
            else if (leg.type == QLatin1String("subway"))
                vehicle = tr("Subway");
            else if (leg.type == QLatin1String("ferry"))
                vehicle = tr("Ferry");
            title = leg.line.isEmpty() ? vehicle : tr("%1 %2").arg(vehicle, leg.line);
            description = tr("%1 → %2 · %n stop(s)", nullptr, leg.stops).arg(leg.from, leg.to);
            if (leg.transferTime > 0)
                description += tr(" · Change: %1 estimated").arg(formatDuration(leg.transferTime));
            if (!leg.interval.trimmed().isEmpty())
                description += tr(" · Interval: %1").arg(leg.interval);
            description += tr(" · Departure times unavailable");
            if (leg.estimated)
                description += tr(" · Route geometry unavailable; map line is approximate");
            description += tr(" · %1").arg(formatDuration(leg.duration));
        }
        legs.append(QVariantMap{
            {QStringLiteral("title"), title}, {QStringLiteral("description"), description},
            {QStringLiteral("location"), leg.start}, {QStringLiteral("walking"), leg.walking()},
            {QStringLiteral("interval"), leg.interval}, {QStringLiteral("transferTime"), leg.transferTime},
            {QStringLiteral("estimated"), leg.estimated},
            {QStringLiteral("stops"), stops}
        });
    }
    return legs;
}

int RoutePlanner::transitIndex() const
{
    return m_transitIndex;
}

void RoutePlanner::setTransitIndex(int index)
{
    if (index < 0 || index >= m_route.transit.size() || index == m_transitIndex)
        return;
    m_transitIndex = index;
    emit routeChanged();
}

const RouteProvider::TransitItinerary *RoutePlanner::transitItinerary() const
{
    return m_state == Ready && publicTransport() && m_transitIndex >= 0
        && m_transitIndex < m_route.transit.size() ? &m_route.transit.at(m_transitIndex) : nullptr;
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

double RoutePlanner::pointAnnouncementRadius(double speed, int seconds) const
{
    const double base = RouteProvider::profileSpeed(m_profile);
    return int(seconds * base * arrivalDistanceFactors[arrivalDistance()])
        * (std::isfinite(speed) ? std::max(base, speed) : base) / base;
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

double RoutePlanner::arrivalRadius() const
{
    const double base = std::round(std::max(12.0, RouteProvider::profileSpeed(m_profile) * 5));
    return int(base * arrivalDistanceFactors[arrivalDistance()]);
}

void RoutePlanner::setShowArrivalTime(bool show)
{
    if (show == showArrivalTime())
        return;
    m_showArrivalTime.insert(m_profile, show);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/showArrivalTime/") + m_profile, show);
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
    m_showIntermediateArrivalTime.insert(m_profile, show);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/showIntermediateArrivalTime/") + m_profile, show);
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
    m_speakStreetNames.insert(autoFollowProfile(), enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/speakStreetNames/") + autoFollowProfile(), enabled);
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
    m_speakExitNumbers.insert(autoFollowProfile(), enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/speakExitNumbers/") + autoFollowProfile(), enabled);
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
    m_speakGpsStatus.insert(autoFollowProfile(), enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/speakGpsStatus/") + autoFollowProfile(), enabled);
    emit speakGpsStatusChanged();
}

void RoutePlanner::setTurnByTurnDirections(bool enabled)
{
    if (enabled == turnByTurnDirections())
        return;
    m_turnByTurnDirections.insert(autoFollowProfile(), enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/turnByTurnDirections/") + autoFollowProfile(), enabled);
    emit turnByTurnDirectionsChanged();
}

int RoutePlanner::keepInforming() const
{
    return m_keepInforming.value(autoFollowProfile(), m_keepInforming.value(m_profile, 0));
}

void RoutePlanner::setKeepInforming(int minutes)
{
    static constexpr int values[] = {0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30};
    if (std::find(std::begin(values), std::end(values), minutes) == std::end(values)
        || minutes == keepInforming())
        return;
    m_keepInforming.insert(autoFollowProfile(), minutes);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/keepInforming/") + autoFollowProfile(), minutes);
    emit keepInformingChanged();
}

int RoutePlanner::spokenWarnings() const
{
    const int fallback = m_spokenWarnings.value(m_profile, defaultSpokenWarnings
        | (m_profile == QStringLiteral("car") ? Pedestrians : 0));
    if (autoFollowProfile() == m_profile)
        return fallback;
    const int saved = m_spokenWarnings.value(autoFollowProfile(), fallback);
    const int road = (!m_settings || m_settings->contains(QStringLiteral("navigation/spokenWarnings/") + autoFollowProfile()))
        ? saved : fallback;
    const int events = (!m_settings || m_settings->contains(QStringLiteral("navigation/spokenRouteEvents/") + autoFollowProfile()))
        ? saved : fallback;
    return (road & ~routeEventWarnings) | (events & routeEventWarnings);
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

void RoutePlanner::setSpokenWarning(SpokenWarning warning, bool enabled)
{
    switch (warning) {
    case TrafficWarnings:
    case Cameras:
    case Pedestrians:
    case Tunnels:
    case SpeedLimit:
    case RouteRecalculation:
    case RouteDeviation:
        break;
    default:
        return;
    }

    const int current = spokenWarnings();
    const int next = enabled ? current | warning : current & ~warning;
    if (next == current)
        return;
    m_spokenWarnings.insert(autoFollowProfile(), next);
    if (m_settings) {
        if (warning & routeEventWarnings)
            m_settings->setValue(QStringLiteral("navigation/spokenRouteEvents/") + autoFollowProfile(),
                                 next & routeEventWarnings);
        else
            m_settings->setValue(QStringLiteral("navigation/spokenWarnings/") + autoFollowProfile(),
                                 next & ~routeEventWarnings);
    }
    if (warning == RouteDeviation)
        m_deviationRepeatAfter = 0;
    if (warning == SpeedLimit)
        m_announcements.resetSpeedWarning();
    emit spokenWarningsChanged();
}

bool RoutePlanner::alwaysShowSpeedLimit() const
{
    return m_alwaysShowSpeedLimit.value(autoFollowProfile(), m_alwaysShowSpeedLimit.value(m_profile));
}

void RoutePlanner::setAlwaysShowSpeedLimit(bool always)
{
    if (always == alwaysShowSpeedLimit())
        return;
    m_alwaysShowSpeedLimit.insert(autoFollowProfile(), always);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/alwaysShowSpeedLimit/") + autoFollowProfile(), always);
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
    m_voiceMuted.insert(autoFollowProfile(), muted);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/voiceMute/") + autoFollowProfile(), muted);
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
    m_voiceMuted.clear();
    settings.beginGroup(QStringLiteral("navigation/voiceMute"));
    for (const auto &profile : settings.childKeys())
        m_voiceMuted.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_voiceProviders.clear();
    settings.beginGroup(QStringLiteral("navigation/voiceProvider"));
    for (const auto &profile : settings.childKeys()) {
        const auto provider = settings.value(profile).toString();
        if (!provider.isEmpty())
            m_voiceProviders.insert(profile, provider);
    }
    settings.endGroup();
    m_speakStreetNames.clear();
    settings.beginGroup(QStringLiteral("navigation/speakStreetNames"));
    for (const auto &profile : settings.childKeys())
        m_speakStreetNames.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_speakExitNumbers.clear();
    settings.beginGroup(QStringLiteral("navigation/speakExitNumbers"));
    for (const auto &profile : settings.childKeys())
        m_speakExitNumbers.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_turnByTurnDirections.clear();
    settings.beginGroup(QStringLiteral("navigation/turnByTurnDirections"));
    for (const auto &profile : settings.childKeys())
        m_turnByTurnDirections.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_keepInforming.clear();
    settings.beginGroup(QStringLiteral("navigation/keepInforming"));
    for (const auto &profile : settings.childKeys()) {
        const int minutes = settings.value(profile).toInt();
        static constexpr int values[] = {0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30};
        if (std::find(std::begin(values), std::end(values), minutes) != std::end(values))
            m_keepInforming.insert(profile, minutes);
    }
    settings.endGroup();
    m_spokenWarnings.clear();
    m_speakGpsStatus.clear();
    settings.beginGroup(QStringLiteral("navigation/speakGpsStatus"));
    for (const auto &profile : settings.childKeys())
        m_speakGpsStatus.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_speedLimitTolerances.clear();
    settings.beginGroup(QStringLiteral("navigation/speedLimitTolerance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double value = settings.value(profile).toDouble(&valid);
        if (valid && std::isfinite(value) && value >= -10.0 && value <= 20.0)
            m_speedLimitTolerances.insert(profile, value);
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/spokenWarnings"));
    for (const auto &profile : settings.childKeys())
        m_spokenWarnings.insert(profile, settings.value(profile).toInt() | routeEventWarnings);
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/spokenRouteEvents"));
    for (const auto &profile : settings.childKeys()) {
        const int roadWarnings = m_spokenWarnings.value(profile, defaultSpokenWarnings
            | (profile == QStringLiteral("car") ? Pedestrians : 0)) & ~routeEventWarnings;
        m_spokenWarnings.insert(profile, roadWarnings | (settings.value(profile).toInt() & routeEventWarnings));
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/showArrivalTime"));
    for (const auto &profile : settings.childKeys())
        m_showArrivalTime.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_showIntermediateArrivalTime.clear();
    settings.beginGroup(QStringLiteral("navigation/showIntermediateArrivalTime"));
    for (const auto &profile : settings.childKeys())
        m_showIntermediateArrivalTime.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    m_arrivalDistances.clear();
    m_snapToRoad.clear();
    settings.beginGroup(QStringLiteral("navigation/snapToRoad"));
    for (const auto &profile : settings.childKeys())
        m_snapToRoad.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/arrivalDistance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int choice = settings.value(profile).toInt(&valid);
        if (valid && choice >= ArrivalEarly && choice <= ArrivalVeryLate)
            m_arrivalDistances.insert(profile, static_cast<ArrivalDistance>(choice));
    }
    settings.endGroup();
    m_alwaysShowSpeedLimit.clear();
    settings.beginGroup(QStringLiteral("navigation/alwaysShowSpeedLimit"));
    for (const auto &profile : settings.childKeys())
        m_alwaysShowSpeedLimit.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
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
    emit autoFollowDelayChanged();
    emit routingOptionsChanged();
    emit avoidedRoadsChanged();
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
        if (m_destinationSet) {
            saved.insert(QStringLiteral("destination"), m_end);
            saved.insert(QStringLiteral("trackTargets"), true);
            QVariantList stops;
            for (qsizetype i = m_passedStops; i < m_stops.size(); ++i)
                stops.append(m_stops.at(i));
            saved.insert(QStringLiteral("stops"), stops);
        } else if (!m_route.points.isEmpty())
            saved.insert(QStringLiteral("destination"), m_route.points.constLast());
        saved.insert(QStringLiteral("segment"), m_track.segment);
        saved.insert(QStringLiteral("route"), m_track.route);
        saved.insert(QStringLiteral("reverse"), m_track.reverse);
        saved.insert(QStringLiteral("fromBeginning"), m_trackFromBeginning);
        saved.insert(QStringLiteral("routeConnections"), m_trackRouteConnections);
        saved.insert(QStringLiteral("connectRoutePointsStraight"), m_track.connectRoutePointsStraight);
        if (m_trackRemaining >= 0 && std::isfinite(m_trackRemaining))
            saved.insert(QStringLiteral("remaining"), m_trackRemaining);
    } else {
        if (!m_destinationSet) {
            clearNavigation();
            return;
        }
        saved.insert(QStringLiteral("destination"), m_end);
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
    if (file.isEmpty()) {
        valid = valid && validPoint(destination);
        for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
            valid = valid && validPoint(stop);
    } else {
        bool segmentOk = false, routeOk = false;
        const int segment = saved.value(QStringLiteral("segment")).toInt(&segmentOk);
        const int route = saved.value(QStringLiteral("route")).toInt(&routeOk);
        valid = valid && segmentOk && routeOk && segment >= -1 && route >= -1;
        if (saved.value(QStringLiteral("trackTargets")).toBool()) {
            valid = valid && validPoint(destination);
            for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
                valid = valid && validPoint(stop);
        }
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
    if (!m_guiding || !m_latestFix.isValid() || voiceMuted() || voiceProvider() == QStringLiteral("disabled"))
        return;
    if (m_turnAroundAnnounced) {
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
        return;
    }
    // A manual repeat uses the profile's default speed for prompt timing.
    announce(m_latestProgress, QGeoPositionInfo(), true);
}

void RoutePlanner::announce(const RouteProgress::Update &originalProgress, const QGeoPositionInfo &fix, bool repeat)
{
    auto progress = originalProgress;
    const auto *directions = &m_route.steps;
    if (progress.guidanceStep >= 0 && m_progress.guidanceDirections()) {
        directions = &m_progress.guidanceDirections()->directions;
        progress.spokenStep = progress.guidanceStep;
        progress.spokenDistance = progress.guidanceDistance;
        progress.followingStep = progress.guidanceFollowingStep;
        progress.followingDistance = progress.guidanceFollowingDistance;
    }
    if (progress.spokenStep < 0)
        return;
    const bool destination = progress.spokenStep == directions->size();
    const auto *step = destination ? nullptr : &directions->at(progress.spokenStep);
    const bool keep = step && (step->turn == QStringLiteral("KL") || step->turn == QStringLiteral("KR"));
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const bool periodic = std::isfinite(progress.spokenDistance) && progress.spokenDistance > 0
        && keepInforming() > 0 && m_lastSpokenAt && now - *m_lastSpokenAt > qint64(keepInforming()) * 60'000
        && !voiceMuted() && voiceProvider() != QStringLiteral("disabled");
    const auto prompt = repeat ? RouteAnnouncements::repeat(progress.spokenDistance, speed, m_profile,
                                                             arrivalDistanceFactors[arrivalDistance()])
        : periodic ? RouteAnnouncements::Continue
        : m_announcements.update(progress.spokenStep, progress.spokenDistance, speed, m_profile, keep,
                                 arrivalDistanceFactors[arrivalDistance()]);
    if (prompt == RouteAnnouncements::Now)
        m_deviationRepeatAfter = 0;
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || prompt == RouteAnnouncements::None)
        return;
    const auto distance = formatDistance(progress.spokenDistance);
    const auto *following = progress.followingStep >= 0
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance, speed, m_profile,
                                                      arrivalDistanceFactors[arrivalDistance()])
        ? &directions->at(progress.followingStep) : nullptr;
    const bool followingIntermediate = prompt == RouteAnnouncements::Now && step
        && step->turn != QLatin1String("C") && progress.guidanceStep >= 0
        && m_progress.guidanceDirections() && progress.followingStep >= 0
        && m_progress.guidanceDirections()->stopDirections.contains(progress.followingStep)
        && directions->at(progress.followingStep).turn == QLatin1String("C")
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance / 1.2, 0, m_profile);
    const auto lastSpokenStep = step && std::none_of(directions->cbegin() + progress.spokenStep + 1,
        directions->cend(), [](const auto &direction) { return !direction.skipSpeech; });
    const double destinationDistance = std::max(0.0, progress.remaining - progress.spokenDistance);
    const bool followingDestination = prompt == RouteAnnouncements::Now && step && lastSpokenStep
        && step->turn != QLatin1String("C") && progress.followingStep < 0
        && destinationDistance > 0
        && RouteAnnouncements::includesFollowingTurn(prompt, destinationDistance / 1.2, 0, m_profile);
    const bool intermediateTurnArrival = progress.guidanceIntermediate && step
        && step->turn != QLatin1String("C")
        && m_announcements.intermediateTurnArrival(progress.spokenStep, progress.spokenDistance, m_profile, prompt, repeat);
    const bool straightIntermediate = progress.guidanceIntermediate && step && step->turn == QLatin1String("C");
    const bool straightArrival = straightIntermediate
        && m_announcements.intermediateStraightArrival(progress.spokenStep, prompt, repeat);
    if (!turnByTurnDirections() && prompt != RouteAnnouncements::Continue) {
        // Android suppresses maneuvers, not arrival announcements. Straight
        // intermediate arrivals also retain the independently spoken distance.
        if (straightArrival) {
            const auto text = tr("Continue for %1, then arrive at the intermediate destination.").arg(distance);
            if (voiceProvider().startsWith(QLatin1String("recorded:"))) {
                emit speakCommands(text, {
                    QVariantMap{{QStringLiteral("name"), QStringLiteral("go_ahead")},
                                {QStringLiteral("args"), QVariantList{progress.spokenDistance, QVariantMap{}}}},
                    QVariantMap{{QStringLiteral("name"), QStringLiteral("and_arrive_intermediate")},
                                {QStringLiteral("args"), QVariantList{QString()}}}
                });
            } else {
                emit speak(text);
            }
        } else if (intermediateTurnArrival || followingIntermediate) {
            announceCommand(tr("Arrive at the intermediate destination."),
                            QStringLiteral("and_arrive_intermediate"), {QString()});
        }
        return;
    }
    const bool straightApproach = straightIntermediate && prompt == RouteAnnouncements::Approach
        && following && following->turn != QLatin1String("C");
    if (straightIntermediate && (prompt == RouteAnnouncements::Prepare || prompt == RouteAnnouncements::Approach)
        && !straightArrival && !straightApproach)
        return;
    const auto savedStep = step ? std::optional<RouteProvider::Step>(*step) : std::nullopt;
    const auto savedFollowing = following ? std::optional<RouteProvider::Step>(*following) : std::nullopt;
    QString currentRef, currentName;
    if (progress.matchedEdge >= 0) {
        for (const auto &span : m_route.roads) {
            if (span.first <= progress.matchedEdge && progress.matchedEdge < span.last) {
                currentRef = span.ref;
                currentName = span.road.name;
                break;
            }
        }
    }
    const bool namesEnabled = speakStreetNames();
    const bool exitsEnabled = speakExitNumbers();
    const auto followingDistance = formatDistance(followingDestination ? destinationDistance : progress.followingDistance);
    const auto render = [savedStep, savedFollowing, currentRef, currentName, namesEnabled, exitsEnabled,
                         followingDistance, distance, prompt, destination, followingIntermediate, followingDestination,
                         intermediateTurnArrival, straightIntermediate, straightArrival, progress](const QString &locale) {
    const auto *step = savedStep ? &*savedStep : nullptr;
    const auto *following = savedFollowing ? &*savedFollowing : nullptr;
    const auto spokenInstruction = [&](const RouteProvider::Step *turn) {
        if (!turn)
            return QString();
        const auto street = namesEnabled
            ? RouteAnnouncements::spokenStreet(turn->streetRef, turn->streetName, locale)
            : QString();
        auto instruction = turn->instruction;
        if (exitsEnabled && !turn->exitRef.isEmpty())
            instruction = tr("%1 toward exit %2").arg(instruction, speakableExit(turn->exitRef));
        return street.isEmpty() ? instruction : tr("%1 onto %2").arg(instruction, street);
    };
    QString message;
    switch (prompt) {
    case RouteAnnouncements::Continue:
        message = tr("Continue for %1.").arg(distance);
        if (step && exitsEnabled && !step->exitRef.isEmpty())
            message = tr("Continue for %1. Then %2.").arg(distance, spokenInstruction(step));
        else if (step && namesEnabled) {
            const auto street = RouteAnnouncements::spokenStreet(step->streetRef, step->streetName, locale);
            if (!street.isEmpty())
                message = tr("Continue for %1 toward %2.").arg(distance, street);
            else {
                const auto current = RouteAnnouncements::spokenStreet(currentRef, currentName, locale);
                if (!current.isEmpty())
                    message = tr("Continue for %1 on %2.").arg(distance, current);
            }
        }
        break;
    case RouteAnnouncements::Prepare:
    case RouteAnnouncements::Approach:
        if (straightIntermediate && !following) {
            if (straightArrival)
                message = tr("Continue for %1, then arrive at the intermediate destination.").arg(distance);
            break;
        }
        if (destination) {
            message = tr("Destination in %1.").arg(distance);
            break;
        }
        message = straightIntermediate ? tr("Continue for %1.").arg(distance)
                                       : tr("In %1: %2.").arg(distance, spokenInstruction(step));
        if (following) {
            const auto &turn = following->turn;
            if (turn == QStringLiteral("TL") || turn == QStringLiteral("TSLL") || turn == QStringLiteral("TSHL")
                || turn == QStringLiteral("TU") || turn == QStringLiteral("KL")) {
                message = straightIntermediate ? tr("Continue for %1. Then bear left.").arg(distance)
                                               : tr("In %1: %2. Then bear left.").arg(distance, spokenInstruction(step));
            } else if (turn == QStringLiteral("TR") || turn == QStringLiteral("TSLR") || turn == QStringLiteral("TSHR")
                       || turn == QStringLiteral("TRU") || turn == QStringLiteral("KR")) {
                message = straightIntermediate ? tr("Continue for %1. Then bear right.").arg(distance)
                                               : tr("In %1: %2. Then bear right.").arg(distance, spokenInstruction(step));
            }
        }
        if (intermediateTurnArrival || straightArrival)
            message += tr(" Then arrive at the intermediate destination.");
        break;
    case RouteAnnouncements::Now:
        if (!step)
            break;
        if (following && following->turn != QStringLiteral("C") && following->turn != QStringLiteral("TRU")
            && !spokenInstruction(following).isEmpty()) {
            message = tr("%1. Then in %2: %3.").arg(spokenInstruction(step),
                followingDistance, spokenInstruction(following));
        } else if (followingIntermediate) {
            message = tr("%1. Continue for %2, then arrive at the intermediate destination.")
                          .arg(spokenInstruction(step), followingDistance);
        } else if (followingDestination) {
            message = tr("%1. Continue for %2, then arrive at the destination.")
                          .arg(spokenInstruction(step), followingDistance);
        } else if (step->turn != QStringLiteral("C")) {
            message = spokenInstruction(step);
        }
        break;
    case RouteAnnouncements::None:
        break;
    }
    return message;
    };
    const auto text = render(QLocale().name());
    if (!text.isEmpty()) {
        const QHash<QString, QString> turns{{QStringLiteral("TL"), QStringLiteral("left")},
            {QStringLiteral("TR"), QStringLiteral("right")}, {QStringLiteral("TSLL"), QStringLiteral("left_sl")},
            {QStringLiteral("TSLR"), QStringLiteral("right_sl")}, {QStringLiteral("TSHL"), QStringLiteral("left_sh")},
            {QStringLiteral("TSHR"), QStringLiteral("right_sh")}, {QStringLiteral("KL"), QStringLiteral("left_keep")},
            {QStringLiteral("KR"), QStringLiteral("right_keep")}};
        const auto command = [](const QString &name, const QVariantList &args = {}) -> QVariant {
            return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
        };
        const auto maneuver = [&](const RouteProvider::Step *target, double metres, bool prepare, bool allowExit = true) -> QVariant {
            if (!target)
                return {};
            const auto code = target->turn;
            if (allowExit && turns.contains(code) && !prepare && speakExitNumbers() && !target->exitRef.isEmpty()) {
                const QString exitString = speakableExit(target->exitRef);
                qsizetype digits = 0;
                while (digits < target->exitRef.size() && target->exitRef.at(digits).isDigit())
                    ++digits;
                bool ok = false;
                const int number = target->exitRef.left(digits).toInt(&ok);
                // The English recorded package only contains ordinal clips for
                // exits 1–17; do not silently drop unsupported exit numbers.
                if (!ok || number < 1 || number > 17 || digits != target->exitRef.size())
                    return {};
                return command(QStringLiteral("take_exit"),
                               {turns.value(code), metres, exitString, ok ? number : -1, QVariantMap{}});
            }
            if (code == QLatin1String("C") && !prepare)
                return command(QStringLiteral("go_ahead"), {metres, QVariantMap{}});
            if (turns.contains(code))
                return command(prepare ? QStringLiteral("prepare_turn") : QStringLiteral("turn"),
                               {turns.value(code), metres, QVariantMap{}});
            if (code == QLatin1String("TU") || code == QLatin1String("TRU"))
                return command(prepare ? QStringLiteral("prepare_make_ut") : QStringLiteral("make_ut"),
                               {metres, QVariantMap{}});
            if (code.startsWith(QLatin1String("RNDB")) || code.startsWith(QLatin1String("RNLB"))) {
                bool ok = false;
                const int exit = code.mid(4).toInt(&ok);
                if (ok && exit > 0)
                    return command(prepare ? QStringLiteral("prepare_roundabout") : QStringLiteral("roundabout"),
                                   prepare ? QVariantList{metres, exit, QVariantMap{}}
                                           : QVariantList{metres, target->turnAngle, exit, QVariantMap{}});
            }
            return {};
        };
        QVariantList commands;
        if (prompt == RouteAnnouncements::Continue) {
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}});
            if (step && speakExitNumbers() && !step->exitRef.isEmpty()) {
                const auto exit = maneuver(step, -1, false);
                if (exit.isValid())
                    commands << command(QStringLiteral("then")) << exit;
                else
                    commands.clear();
            }
        } else if (straightArrival && !straightApproach)
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}})
                     << command(QStringLiteral("and_arrive_intermediate"), {QString()});
        else if (destination)
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}})
                     << command(QStringLiteral("and_arrive_destination"), {QString()});
        else if (const auto first = maneuver(step, prompt == RouteAnnouncements::Now ? -1 : progress.spokenDistance,
                                             prompt == RouteAnnouncements::Prepare); first.isValid()) {
            commands << first;
            if (followingIntermediate || followingDestination) {
                commands << command(QStringLiteral("then"))
                         << command(QStringLiteral("go_ahead"), {followingDestination ? destinationDistance
                                                                                     : progress.followingDistance, QVariantMap{}})
                         << command(followingIntermediate ? QStringLiteral("and_arrive_intermediate")
                                                          : QStringLiteral("and_arrive_destination"), {QString()});
            } else if (following && !(prompt == RouteAnnouncements::Now
                                      && (following->turn == QLatin1String("TRU")
                                          || following->turn == QLatin1String("C")))) {
                QVariant next;
                if (prompt == RouteAnnouncements::Now)
                    next = maneuver(following, progress.followingDistance, false, false);
                else if (turns.value(following->turn).startsWith(QLatin1String("left")) || following->turn == QLatin1String("TU"))
                    next = command(QStringLiteral("bear_left"), {QVariantMap{}});
                else if (turns.value(following->turn).startsWith(QLatin1String("right")) || following->turn == QLatin1String("TRU"))
                    next = command(QStringLiteral("bear_right"), {QVariantMap{}});
                if (next.isValid())
                    commands << command(QStringLiteral("then")) << next;
                else {
                    bool validExit = false;
                    const int exit = following->turn.mid(4).toInt(&validExit);
                    const bool roundabout = (following->turn.startsWith(QLatin1String("RNDB"))
                                             || following->turn.startsWith(QLatin1String("RNLB")))
                        && validExit && exit > 0;
                    if (prompt != RouteAnnouncements::Approach
                        || (!roundabout && following->turn != QLatin1String("C")))
                        commands.clear();
                }
            }
        }
        if ((intermediateTurnArrival || (straightArrival && straightApproach)) && !commands.isEmpty())
            commands << command(QStringLiteral("and_arrive_intermediate"), {QString()});
        const auto previousRenderer = std::move(m_maneuverRenderer);
        m_maneuverRenderer = render;
        if (voiceProvider().startsWith(QLatin1String("recorded:")) && !commands.isEmpty())
            emit speakCommands(text, commands);
        else
            emit speak(text);
        m_maneuverRenderer = previousRenderer;
    }
}

void RoutePlanner::announceWarnings(const RouteProgress::Update &progress, const QGeoPositionInfo &fix)
{
    if (progress.matchedEdge < 0)
        return;

    const int warnings = spokenWarnings();
    const bool audible = !voiceMuted() && voiceProvider() != QStringLiteral("disabled");
    const auto timestamp = fix.timestamp().toMSecsSinceEpoch();
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const double limit = m_route.maximumSpeedAt(progress.matchedEdge);
    if (audible && (warnings & SpeedLimit) && limit > 0 && limit != 40
        && fix.hasAttribute(QGeoPositionInfo::GroundSpeed)
        && std::isfinite(speed) && speed > limit + speedLimitTolerance() / 3.6
        && m_announcements.speedingWarningDue(timestamp)) {
        // Android's speed alarm uses mph for imperial speed preferences and
        // km/h otherwise; its second argument remains metres per second.
        const auto unit = speedUnit();
        const bool imperial = unit == UnitFormatter::MilesPerHour || unit == UnitFormatter::MinutesPerMile
            || unit == UnitFormatter::Knots;
        announceCommand(tr("Speed limit: %1.").arg(UnitFormatter::speedLimit(limit, unit, true)),
                        QStringLiteral("speed_alarm"), {qRound(limit * 3.6 / (imperial ? 1.6 : 1.0)), speed});
    }

    const double defaultSpeed = RouteProvider::profileSpeed(m_profile);
    const double approachSpeed = std::isfinite(speed) ? std::max(defaultSpeed, speed) : defaultSpeed;
    const auto alarmRadius = [&](int seconds) {
        return int(seconds * defaultSpeed * arrivalDistanceFactors[arrivalDistance()]) * approachSpeed / defaultSpeed;
    };
    const double longRadius = alarmRadius(12);
    const double shortRadius = alarmRadius(7);
    const auto &alarms = m_route.alarms;
    const auto duplicateAlarms = duplicateAlarmIndexes();
    QStringList messages;
    QVariantList alertCommands;
    using AlarmType = RouteProvider::AlarmType;
    for (auto index = m_nextAlarm; index < alarms.size(); ++index) {
        const auto &alarm = alarms.at(index);
        if (m_seenAlarms.contains(index))
            continue;
        if (duplicateAlarms.contains(index)) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.first < 0 || alarm.last < alarm.first || alarm.last >= m_route.points.size()) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.last <= progress.matchedEdge
            || (alarm.type == AlarmType::Tunnel && alarm.terminalTunnel && alarm.first < progress.currentNode)) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.type == AlarmType::Tunnel && !alarm.terminalTunnel && alarm.first > progress.currentNode
            && alarm.last > progress.currentNode)
            continue;
        const double distance = m_progress.distanceToPoint(progress, alarm.first);
        if (distance > longRadius)
            break;
        const bool shortWarning = alarm.type == AlarmType::TrafficCalming || alarm.type == AlarmType::Hazard;
        const bool roundaboutPedestrian = alarm.type == AlarmType::PedestrianCrossing && index > 0
            && progress.immediateStep >= 0 && progress.immediateStep < m_route.steps.size()
            && (m_route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNDB"))
                || m_route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNLB")));
        if ((shortWarning || roundaboutPedestrian) && distance > shortRadius)
            continue;
        m_seenAlarms.insert(index);

        int preference = TrafficWarnings;
        switch (alarm.type) {
        case AlarmType::SpeedCamera:
        case AlarmType::RedLightCamera:
            preference = Cameras;
            break;
        case AlarmType::PedestrianCrossing:
            preference = Pedestrians;
            break;
        case AlarmType::Tunnel:
            preference = Tunnels;
            break;
        default:
            break;
        }
        if (!audible || !(warnings & preference))
            continue;
        if (shortWarning) {
            auto prior = m_recentAlarms.find(alarm.type);
            if (prior != m_recentAlarms.end()) {
                if (timestamp < prior->second)
                    prior->second = timestamp;
                const auto [point, time] = *prior;
                const auto location = m_route.points.at(alarm.first);
                const auto previous = m_route.points.at(point);
                if (timestamp - time < 30'000 || QGeoCoordinate(location.y(), location.x())
                        .distanceTo({previous.y(), previous.x()}) <= shortRadius)
                    continue;
            }
        }
        // WaypointHelper marks all eligible alarms announced, then dispatches
        // only the first approach alarm in this location update.
        if (!messages.isEmpty())
            continue;
        if (shortWarning)
            m_recentAlarms.insert(alarm.type, {alarm.first, timestamp});
        messages.append(tr("Attention: %1.").arg(RouteProvider::alarmName(alarm.type)));
        QString type;
        switch (alarm.type) {
        case AlarmType::SpeedCamera: type = QStringLiteral("SPEED_CAMERA"); break;
        case AlarmType::RedLightCamera: type = QStringLiteral("RED_LIGHT_CAMERA"); break;
        case AlarmType::Stop: type = QStringLiteral("STOP"); break;
        case AlarmType::TollBooth: type = QStringLiteral("TOLL_BOOTH"); break;
        case AlarmType::BorderControl: type = QStringLiteral("BORDER_CONTROL"); break;
        case AlarmType::TrafficCalming: type = QStringLiteral("TRAFFIC_CALMING"); break;
        case AlarmType::Hazard: type = QStringLiteral("HAZARD"); break;
        case AlarmType::RailwayCrossing: type = QStringLiteral("RAILWAY"); break;
        case AlarmType::PedestrianCrossing: type = QStringLiteral("PEDESTRIAN"); break;
        case AlarmType::Tunnel: type = QStringLiteral("TUNNEL"); break;
        }
        alertCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("attention")},
                                     {QStringLiteral("args"), QVariantList{type}}};
    }
    while (m_seenAlarms.remove(m_nextAlarm))
        ++m_nextAlarm;
    if (!messages.isEmpty()) {
        const auto text = messages.join(QLatin1Char(' '));
        if (voiceProvider().startsWith(QLatin1String("recorded:")))
            emit speakCommands(text, alertCommands);
        else
            emit speak(text);
    }
}

void RoutePlanner::resetRouteWarnings()
{
    m_turnAroundAnnounced = false;
    m_nextAlarm = 0;
    m_seenAlarms.clear();
    m_recentAlarms.clear();
}

void RoutePlanner::announceRoute(bool recalculated)
{
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || m_route.distance <= 0
        || (recalculated && !(spokenWarnings() & RouteRecalculation)))
        return;

    const auto distance = formatDistance(m_route.distance);
    const auto duration = formatDuration(m_route.duration);
    announceCommand(recalculated ? tr("Route recalculated. %1, %2.").arg(distance, duration)
                                  : tr("Route calculated. %1, %2.").arg(distance, duration),
                    recalculated ? QStringLiteral("route_recalc") : QStringLiteral("route_new_calc"),
                    {m_route.distance, qRound(m_route.duration)});
}

void RoutePlanner::announceCommand(const QString &text, const QString &name, const QVariantList &args)
{
    if (voiceProvider().startsWith(QLatin1String("recorded:")))
        emit speakCommands(text, {QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}}});
    else
        emit speak(text);
}

void RoutePlanner::announceDeviation(const RouteProgress::Update &progress, qint64 timestamp)
{
    if (!(spokenWarnings() & RouteDeviation) || voiceMuted()
        || voiceProvider() == QStringLiteral("disabled") || progress.matchedEdge < 0)
        return;

    const double threshold = 20 * RouteProvider::profileSpeed(m_profile)
        * (2 - arrivalDistanceFactors[arrivalDistance()]);
    if (progress.distanceFromRoute > threshold) {
        if (m_deviationRepeatAfter && timestamp < m_deviationAnnouncedAt) {
            m_deviationAnnouncedAt = timestamp;
            return;
        }
        if (m_deviationRepeatAfter
            && quint64(timestamp) - quint64(m_deviationAnnouncedAt) <= quint64(m_deviationRepeatAfter))
            return;
        if (!m_deviationRepeatAfter) {
            m_deviationRepeatAfter = 60'000;
        } else {
            // Java's long *= 2.5 converts through double, then saturates on overflow.
            const double next = double(m_deviationRepeatAfter) * 2.5;
            const auto max = std::numeric_limits<qint64>::max();
            m_deviationRepeatAfter = next >= double(max) ? max : qint64(next);
        }
        m_deviationAnnouncedAt = timestamp;
        announceCommand(tr("You are %1 off route.").arg(formatDistance(progress.distanceFromRoute)),
                        QStringLiteral("off_route"), {progress.distanceFromRoute});
    } else if (m_deviationRepeatAfter && progress.distanceFromRoute < 0.3 * threshold) {
        m_deviationRepeatAfter = 0;
        announceCommand(tr("You are back on the route."), QStringLiteral("back_on_route"));
    }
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

void RoutePlanner::beginLinkedRoute(const NavigationLink &link, const QGeoPositionInfo &fix)
{
    clear();
    if (RouteProvider::supportsProfile(link.profile)) {
        setProfile(link.profile);
        applyLinkedRoutingParameters(link);
    }
    m_end = {link.end.longitude(), link.end.latitude()};
    m_destinationSet = true;
    if (link.end.isValid())
        emit navigationTargetSelected(m_end);
    if (!publicTransport()) {
        for (const auto &stop : link.stops) {
            m_stops.append({stop.longitude(), stop.latitude()});
            if (stop.isValid())
                emit navigationTargetSelected({stop.longitude(), stop.latitude()});
        }
        if (!m_stops.isEmpty())
            emit stopsChanged();
    }
    setState(PickStart);
    emit nextTargetChanged();
    const auto start = link.start.isValid() ? link.start : fix.coordinate();
    if (start.isValid())
        choosePoint({start.longitude(), start.latitude()});
    else
        m_waitingForLinkedRouteFix = true;
}

void RoutePlanner::applyLinkedRoutingParameters(const NavigationLink &link)
{
    const auto &parameters = availableParameters();
    if (link.parameters.isEmpty() || parameters.isEmpty())
        return;

    auto &options = m_routingOptions[m_profile];
    options.switches.clear();
    options.groups.clear();
    options.dimensions.clear();
    options.numericChoices.clear();
    if (m_settings) {
        for (const auto &category : {QStringLiteral("switches"), QStringLiteral("groups"),
                                    QStringLiteral("dimensions"), QStringLiteral("numericChoices")})
            m_settings->remove(QStringLiteral("routing/%1/%2").arg(category, m_profile));
    }

    for (const auto &[id, value] : link.parameters) {
        if (id == link.profile)
            continue;
        const auto parameter = std::find_if(parameters.cbegin(), parameters.cend(),
                                            [&id](const auto &entry) { return entry.id == id; });
        if (parameter == parameters.cend())
            continue;
        if (parameter->dimensionDefault) {
            bool ok = false;
            const double dimension = value.toDouble(&ok);
            if (ok)
                setRoutingDimension(id, dimension);
        } else if (!parameter->choices.isEmpty()) {
            setRoutingChoice(id, value);
        } else {
            const bool enabled = value != QLatin1String("false");
            if (enabled == parameter->enabledByDefault)
                options.switches.remove(id);
            else
                options.switches.insert(id, enabled);
            if (m_settings && options.switches.contains(id))
                m_settings->setValue(QStringLiteral("routing/switches/%1/%2").arg(m_profile, id), enabled);
            else if (m_settings)
                m_settings->remove(QStringLiteral("routing/switches/%1/%2").arg(m_profile, id));
        }
    }
    emit routingOptionsChanged();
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

void RoutePlanner::addStop(const QPointF &point)
{
    insertStop(point, 1);
}

bool RoutePlanner::insertStop(const QPointF &point, int position, const QString &name, bool address)
{
    auto &stops = m_editingStops ? m_draftStops : m_stops;
    auto &end = m_editingStops ? m_draftEnd : m_end;
    const auto start = m_editingStops ? m_draftStart
        : m_state == PickStart ? std::nullopt : std::optional{m_start};
    if (m_guiding || m_guidancePaused || followingTrack() || publicTransport()
        || (m_state != Ready && m_state != Failed && m_state != Calculating
            && !(m_editingStops && m_state == PickStart))
        || !QGeoCoordinate(point.y(), point.x()).isValid() || stops.contains(point)
        || !m_destinationSet || start == point || point == end || position < 0 || position > 2)
        return false;
    if (position == 0)
        stops.prepend(point);
    else if (position == 1)
        stops.append(point);
    else {
        if (m_editingStops) {
            if (!m_draftEndName.isEmpty() && !stops.contains(end))
                m_draftStopNames.append({end, m_draftEndName});
            if (m_draftEndAddress && !m_draftAddressStops.contains(end))
                m_draftAddressStops.append(end);
            m_draftEndName = name;
            m_draftEndAddress = address;
        }
        stops.append(end);
        end = point;
    }
    if (m_editingStops) {
        if (position != 2 && !name.isEmpty())
            m_draftStopNames.append({point, name});
        if (position != 2 && address)
            m_draftAddressStops.append(point);
        emit draftStopsChanged();
        return true;
    }
    emit navigationTargetSelected(point, name, address);
    emit stopsChanged();
    emit nextTargetChanged();
    calculate();
    return true;
}

void RoutePlanner::beginStopEdit()
{
    if (m_editingStops)
        return;
    m_stopEditOriginal = m_stops;
    m_draftStops = m_stops;
    m_stopEditStart = m_start;
    m_stopEditEnd = m_end;
    m_draftEnd = m_end;
    m_stopEditProfile = m_profile;
    m_stopEditDestinationSet = m_destinationSet;
    m_stopEditHasStart = m_state != PickStart;
    m_draftStart = m_stopEditHasStart ? std::optional{m_start} : std::nullopt;
    m_editingStops = true;
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

void RoutePlanner::cancelStopEdit()
{
    m_editingStops = false;
    m_draftStart.reset();
    m_draftStops.clear();
    m_draftStopNames.clear();
    m_draftAddressStops.clear();
    m_draftEndName.clear();
    m_draftEndAddress = false;
    m_stopEditOriginal.clear();
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

bool RoutePlanner::applyStopEdit()
{
    if (!m_editingStops || m_guiding || m_guidancePaused || followingTrack() || publicTransport()
        || m_stops != m_stopEditOriginal || m_start != m_stopEditStart
        || m_end != m_stopEditEnd || m_profile != m_stopEditProfile
        || m_destinationSet != m_stopEditDestinationSet
        || (m_state != PickStart) != m_stopEditHasStart)
        return false;
    const bool stopsDiffer = m_stops != m_draftStops;
    const bool startChanged = m_draftStart && (!m_stopEditHasStart || *m_draftStart != m_start);
    const bool endChanged = m_end != m_draftEnd;
    const bool changed = stopsDiffer || startChanged || endChanged;
    QList<QPair<QPointF, QString>> selectedTargets;
    QList<QPointF> selectedAddresses;
    if (changed) {
        if (endChanged)
            selectedTargets.append({m_draftEnd, m_draftEndName});
        if (endChanged && m_draftEndAddress)
            selectedAddresses.append(m_draftEnd);
        for (const auto &stop : std::as_const(m_draftStops)) {
            if (m_stops.contains(stop) || stop == m_end)
                continue;
            const auto named = std::find_if(m_draftStopNames.cbegin(), m_draftStopNames.cend(),
                [&stop](const auto &entry) { return entry.first == stop; });
            selectedTargets.append({stop, named == m_draftStopNames.cend() ? QString{} : named->second});
            if (m_draftAddressStops.contains(stop))
                selectedAddresses.append(stop);
        }
        m_stops = m_draftStops;
        m_end = m_draftEnd;
        if (startChanged)
            m_start = *m_draftStart;
    }
    cancelStopEdit();
    for (const auto &[point, name] : std::as_const(selectedTargets))
        emit navigationTargetSelected(point, name, selectedAddresses.contains(point));
    if (changed) {
        if (stopsDiffer)
            emit stopsChanged();
        if (endChanged)
            emit nextTargetChanged();
        if (startChanged || (m_state != PickStart && m_state != PickDestination))
            calculate();
    }
    return true;
}

bool RoutePlanner::replaceDraftEndpoint(const QPointF &point, bool start, const QString &name, bool address)
{
    if (!m_editingStops || !m_stopEditDestinationSet || m_guiding || m_guidancePaused
        || followingTrack() || publicTransport() || !QGeoCoordinate(point.y(), point.x()).isValid())
        return false;
    if (start)
        m_draftStart = point;
    else {
        m_draftEnd = point;
        m_draftEndName = name;
        m_draftEndAddress = address;
    }
    emit draftEndpointsChanged();
    return true;
}

QGeoCoordinate RoutePlanner::draftStart() const
{
    return m_draftStart ? QGeoCoordinate(m_draftStart->y(), m_draftStart->x()) : QGeoCoordinate{};
}

QGeoCoordinate RoutePlanner::draftDestination() const
{
    return m_editingStops && m_stopEditDestinationSet
        ? QGeoCoordinate(m_draftEnd.y(), m_draftEnd.x()) : QGeoCoordinate{};
}

void RoutePlanner::moveStop(int from, int to)
{
    auto &stops = m_editingStops ? m_draftStops : m_stops;
    if (m_guiding || m_guidancePaused || from < 0 || from >= stops.size() || to < 0 || to >= stops.size() || from == to)
        return;
    stops.move(from, to);
    if (m_editingStops) {
        emit draftStopsChanged();
        return;
    }
    emit stopsChanged();
    if (m_state != PickStart && m_state != PickDestination)
        calculate();
}

void RoutePlanner::sortStopsByDistance(const QGeoCoordinate &currentLocation)
{
    auto &stops = m_editingStops ? m_draftStops : m_stops;
    if (m_guiding || m_guidancePaused || followingTrack() || publicTransport() || !m_destinationSet || stops.size() < 2)
        return;

    // SortTargetPointsTask uses straight-line costs with fixed endpoints. Improve the
    // existing order with segment reversals, keeping equal-cost stops in their current order.
    QList<QGeoCoordinate> path;
    path.reserve(stops.size() + 2);
    const QPointF fallbackStart = m_editingStops ? m_draftStart.value_or(stops.first())
        : m_state == PickStart ? stops.first() : m_start;
    path.append(currentLocation.isValid()
                    ? currentLocation
                    : QGeoCoordinate(fallbackStart.y(), fallbackStart.x()));
    for (const auto &stop : std::as_const(stops))
        path.append(QGeoCoordinate(stop.y(), stop.x()));
    const QPointF end = m_editingStops ? m_draftEnd : m_end;
    path.append(QGeoCoordinate(end.y(), end.x()));

    // For ordinary itineraries solve the fixed-endpoint path exactly. A 2-opt
    // reversal alone can be trapped in a local minimum even with five stops.
    // Keep the existing order on ties, as with the fallback below.
    const int count = stops.size();
    if (count <= 12) {
        const int states = 1 << count;
        const double infinity = std::numeric_limits<double>::infinity();
        QVector<double> distances(path.size() * path.size());
        for (int i = 0; i < path.size(); ++i)
            for (int j = 0; j < path.size(); ++j)
                distances[i * path.size() + j] = stopDistance(path.at(i), path.at(j));
        const auto distance = [&distances, &path](int i, int j) {
            return distances[i * path.size() + j];
        };
        QVector<double> costs(states * count, infinity);
        QVector<int> previous(states * count, -1);
        for (int i = 0; i < count; ++i)
            costs[(1 << i) * count + i] = distance(0, i + 1);
        for (int mask = 1; mask < states; ++mask) {
            for (int last = 0; last < count; ++last) {
                if (!(mask & (1 << last)))
                    continue;
                const int rest = mask ^ (1 << last);
                if (!rest)
                    continue;
                for (int prior = 0; prior < count; ++prior) {
                    if (!(rest & (1 << prior)))
                        continue;
                    const double candidate = costs[rest * count + prior]
                        + distance(prior + 1, last + 1);
                    const int index = mask * count + last;
                    if (candidate < costs[index]) {
                        costs[index] = candidate;
                        previous[index] = prior;
                    }
                }
            }
        }
        double existing = 0;
        for (int i = 0; i + 1 < path.size(); ++i)
            existing += distance(i, i + 1);
        double best = existing;
        int last = -1;
        for (int i = 0; i < count; ++i) {
            const double candidate = costs[(states - 1) * count + i]
                + distance(i + 1, count + 1);
            if (candidate < best) {
                best = candidate;
                last = i;
            }
        }
        if (last == -1)
            return;
        QList<QPointF> sorted(count, QPointF());
        int mask = states - 1;
        for (int i = count - 1; i >= 0; --i) {
            sorted[i] = stops.at(last);
            const int prior = previous[mask * count + last];
            mask ^= 1 << last;
            last = prior;
        }
        stops = std::move(sorted);
        if (m_editingStops)
            emit draftStopsChanged();
        else {
            emit stopsChanged();
            if (m_state != PickStart && m_state != PickDestination)
                calculate();
        }
        return;
    }

    constexpr int maxPasses = 8;
    constexpr qsizetype maxSpan = 64;
    bool changed = false;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool improved = false;
        for (qsizetype first = 1; first < path.size() - 2; ++first) {
            const auto &before = path.at(first - 1);
            for (qsizetype last = first + 1; last < std::min(first + maxSpan, path.size() - 1); ++last) {
                const auto &a = path.at(first);
                const auto &b = path.at(last);
                const auto &after = path.at(last + 1);
                const auto original = stopDistance(before, a) + stopDistance(b, after);
                const auto reversed = stopDistance(before, b) + stopDistance(a, after);
                if (reversed < original) {
                    std::reverse(path.begin() + first, path.begin() + last + 1);
                    improved = true;
                }
            }
        }
        if (!improved)
            break;
        changed = true;
    }
    if (!changed)
        return;
    for (qsizetype i = 0; i < stops.size(); ++i)
        stops[i] = {path.at(i + 1).longitude(), path.at(i + 1).latitude()};
    if (m_editingStops) {
        emit draftStopsChanged();
        return;
    }
    emit stopsChanged();
    if (m_state != PickStart && m_state != PickDestination)
        calculate();
}

void RoutePlanner::removeStop(int index)
{
    auto &stops = m_editingStops ? m_draftStops : m_stops;
    if (m_guiding || m_guidancePaused || index < 0 || index >= stops.size())
        return;
    const auto removed = stops.takeAt(index);
    if (m_editingStops) {
        if (!stops.contains(removed)) {
            m_draftStopNames.removeIf([&removed](const auto &entry) { return entry.first == removed; });
            m_draftAddressStops.removeAll(removed);
        }
        emit draftStopsChanged();
        return;
    }
    emit stopsChanged();
    if (m_state != PickStart && m_state != PickDestination)
        calculate();
}

bool RoutePlanner::canEditRouteTargets() const
{
    return m_destinationSet && !m_editingStops && !m_guiding && !m_guidancePaused
        && !followingTrack() && !publicTransport();
}

bool RoutePlanner::moveRouteTarget(int index, int direction)
{
    const auto destinationIndex = m_stops.size();
    if (!canEditRouteTargets() || index < 0 || index > destinationIndex
        || (direction != -1 && direction != 1))
        return false;
    const auto nextIndex = index + direction;
    if (nextIndex < 0 || nextIndex > destinationIndex)
        return false;
    if (nextIndex < destinationIndex && index < destinationIndex) {
        moveStop(index, nextIndex);
        return true;
    }
    const auto stopIndex = qMin(index, nextIndex);
    qSwap(m_end, m_stops[stopIndex]);
    emit stopsChanged();
    if (m_state != PickStart && m_state != PickDestination)
        calculate();
    return true;
}

bool RoutePlanner::removeRouteTarget(int index, const QPointF &expected)
{
    const auto destinationIndex = m_stops.size();
    if (!canEditRouteTargets() || index < 0 || index > destinationIndex)
        return false;
    if (index < destinationIndex) {
        if (m_stops.at(index) != expected)
            return false;
        removeStop(index);
        return true;
    }
    if (m_end != expected)
        return false;
    if (m_stops.isEmpty()) {
        clear();
        return true;
    }
    m_end = m_stops.takeLast();
    emit stopsChanged();
    if (m_state != PickStart && m_state != PickDestination)
        calculate();
    return true;
}

void RoutePlanner::clear()
{
    if (m_editingStops)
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
