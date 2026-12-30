#include "MapLocation.h"
#include "map/AndroidGeomagneticField.h"

#include <QDateTime>
#include <QGeoPositionInfoSource>
#include <QLoggingCategory>
#include <QPointer>
#include <QScopeGuard>

#include <cmath>
#include <utility>

Q_LOGGING_CATEGORY(locationDiagnostic, "osmlin.location.diagnostic")

namespace {
constexpr qint64 deviceFixClockToleranceMs = 20 * 60 * 1000;
// OsmAnd's network fallback interval. Neither Linux API names the provider.
constexpr qint64 fallbackDelayMs = 12'000;

bool deferCoarseFix(const QGeoPositionInfo &current, const QGeoPositionInfo &next)
{
    const auto error = QGeoPositionInfo::HorizontalAccuracy;
    return current.hasAttribute(error) && current.attribute(error) >= 0
        && current.attribute(error) < 50 && next.hasAttribute(error)
        && next.attribute(error) >= 50
        && current.coordinate().distanceTo(next.coordinate()) <= next.attribute(error);
}

bool diagnosticEnabled()
{
    return qgetenv("OSMLIN_LOCATION_DIAGNOSTIC") == "1";
}

void logFix(const char *origin, const char *result, const QGeoPositionInfo &fix, bool displayed)
{
    if (!diagnosticEnabled())
        return;

    // Report only buckets and flags; never format the position or its timestamp.
    const auto timestamp = fix.timestamp();
    const auto age = timestamp.msecsTo(QDateTime::currentDateTimeUtc());
    const char *ageBucket = !timestamp.isValid() ? "unknown" : age < 0 ? "future"
        : age < 60'000 ? "under_minute" : age < 3'600'000 ? "under_hour" : "hour_or_more";
    const double accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const char *accuracyBucket = !fix.hasAttribute(QGeoPositionInfo::HorizontalAccuracy)
        || !std::isfinite(accuracy) || accuracy < 0 ? "unknown"
        : accuracy < 100 ? "under_100m" : accuracy < 1000 ? "under_1km" : "1km_or_more";
    qCInfo(locationDiagnostic).noquote().nospace()
        << "OSMLIN_LOCATION_DIAG {\"event\":\"fix\",\"origin\":\"" << origin
        << "\",\"result\":\"" << result << "\",\"valid\":" << fix.isValid()
        << ",\"displayed\":" << displayed << ",\"age\":\"" << ageBucket
        << "\",\"accuracy\":\"" << accuracyBucket << "\"}";
}
}

MapLocation::MapLocation(QGeoPositionInfoSource *source, QObject *parent, std::function<QDateTime()> now)
    : QObject(parent), m_now(std::move(now)), m_source(source)
{
    m_refresh.setSingleShot(true);
    m_refresh.setTimerType(Qt::PreciseTimer);
    connect(&m_refresh, &QTimer::timeout, this, &MapLocation::refreshDeviceFix);
    if (m_source) {
        m_source->setParent(this);
        connectSource();
    }
}

void MapLocation::invalidateDeviceFix()
{
    m_waitingForFreshFix = true;
    m_refresh.stop();
    m_fallback = {};
    m_recoveryTime = m_now();
}

QGeoPositionInfo MapLocation::currentDeviceFix() const
{
    if (m_sleeping || m_waitingForFreshFix || !m_deviceFix.isValid()
        || m_deviceFix.timestamp().msecsTo(m_now()) > deviceFixClockToleranceMs)
        return {};
    return m_deviceFix;
}

void MapLocation::scheduleRefresh()
{
    const auto age = qMax<qint64>(0, m_deviceFix.timestamp().msecsTo(m_now()));
    const auto deadline = m_fallback.isValid() ? fallbackDelayMs : deviceFixClockToleranceMs + 1;
    m_refresh.start(int(qMax<qint64>(1, deadline - age)));
}

void MapLocation::refreshDeviceFix()
{
    if (m_sleeping || m_waitingForFreshFix || !m_deviceFix.isValid())
        return;
    if (m_fallback.isValid() && m_deviceFix.timestamp().msecsTo(m_now()) >= fallbackDelayMs) {
        const auto fallback = std::exchange(m_fallback, QGeoPositionInfo());
        if (acceptFix(fallback, "fallback")) {
            emit devicePositionUpdated(fallback.coordinate());
            return;
        }
    }
    if (currentDeviceFix().isValid()) {
        scheduleRefresh();
        return;
    }
    // Expiry alone is not a session boundary: a recent, delayed update
    // can still be useful even if measured shortly before this timer ran.
    m_refresh.stop();
    if (!m_simulating && !m_estimated) {
        displayFix({}, false, false);
        if (m_following)
            setMessage(tr("Waiting for your location…"), true);
    }
}

bool MapLocation::following() const
{
    return m_following;
}

QString MapLocation::message() const
{
    return m_message;
}

QGeoPositionInfo MapLocation::fix() const
{
    return m_fix;
}

double MapLocation::averageSpeed(qint64 now) const
{
    double sum = 0;
    int count = 0;
    for (const auto &sample : m_speedSamples) {
        if (now - sample.first <= 30 * 60 * 1000 && sample.first <= now) {
            sum += sample.second;
            ++count;
        }
    }
    return count ? sum / count : std::numeric_limits<double>::quiet_NaN();
}

void MapLocation::recenter()
{
    const QPointer<MapLocation> self(this);
    if (!m_following) {
        m_following = true;
        m_returnPending = true;
        emit followingChanged();
        if (!self)
            return;
        if (m_fix.isValid()) {
            m_returnPending = false;
            emit centerRequested(m_fix.coordinate(), 15);
        } else {
            setMessage(tr("Waiting for your location…"), true);
        }
    }
    if (!m_simulating && !startUpdates() && m_following) {
        m_following = false;
        m_returnPending = false;
        emit followingChanged();
    }
}

bool MapLocation::startUpdates()
{
    if (m_sleeping) {
        m_restartOnWake = true;
        return true;
    }
    if (!m_source) {
        m_source = QGeoPositionInfoSource::createDefaultSource(this);
        if (!m_source) {
            if (diagnosticEnabled())
                qCInfo(locationDiagnostic).noquote() << "OSMLIN_LOCATION_DIAG {\"event\":\"source_unavailable\"}";
            setMessage(tr("No location service is available."));
            return false;
        }
        connectSource();
    }
    if (!m_started) {
        // Request the best available fix while retaining non-satellite fallback.
        // In Qt's GeoClue backend an unset preference requests no accuracy.
        m_source->setPreferredPositioningMethods(QGeoPositionInfoSource::AllPositioningMethods);
        if (diagnosticEnabled()) {
            const auto supported = m_source->supportedPositioningMethods();
            const auto preferred = m_source->preferredPositioningMethods();
            qCInfo(locationDiagnostic).noquote().nospace()
                << "OSMLIN_LOCATION_DIAG {\"event\":\"source\",\"supported_satellite\":"
                << bool(supported & QGeoPositionInfoSource::SatellitePositioningMethods)
                << ",\"supported_nonsatellite\":"
                << bool(supported & QGeoPositionInfoSource::NonSatellitePositioningMethods)
                << ",\"preferred_satellite\":"
                << bool(preferred & QGeoPositionInfoSource::SatellitePositioningMethods)
                << ",\"preferred_nonsatellite\":"
                << bool(preferred & QGeoPositionInfoSource::NonSatellitePositioningMethods) << "}";
        }
        if (!m_fix.isValid() && !m_waitingForFreshFix)
            acceptFix(m_source->lastKnownPosition(), "last_known");
        m_started = true;
        if (!m_fix.isValid())
            setMessage(tr("Waiting for your location…"), true);
        m_source->startUpdates();
    }
    return m_started;
}

void MapLocation::prepareForSleep(bool sleeping)
{
    if (m_sleeping == sleeping)
        return;
    m_sleeping = sleeping;
    if (diagnosticEnabled())
        qCInfo(locationDiagnostic).noquote() << (sleeping
            ? "OSMLIN_LOCATION_DIAG {\"event\":\"sleep\"}"
            : "OSMLIN_LOCATION_DIAG {\"event\":\"wake\"}");
    if (!sleeping) {
        m_recoveryTime = m_now();
        if (m_restartOnWake) {
            m_restartOnWake = false;
            if (!startUpdates())
                emit updatesStopped();
        }
        return;
    }

    m_restartOnWake = m_started;
    invalidateDeviceFix();
    if (m_started) {
        m_started = false;
        m_source->stopUpdates();
    }
    if (!m_simulating) {
        displayFix({});
        if (m_following)
            setMessage(tr("Waiting for your location…"), true);
    }
    emit suspending();
}

void MapLocation::unlink()
{
    if (!m_following)
        return;
    m_following = false;
    m_returnPending = false;
    const QPointer<MapLocation> self(this);
    setMessage({});
    if (!self)
        return;
    emit followingChanged();
}

void MapLocation::beginSimulation(SimulationSource source)
{
    const auto generation = ++m_simulationGeneration;
    const QPointer<MapLocation> self(this);
    m_simulating = true;
    m_recordGpxSimulation = source == SimulationSource::Gpx;
    m_returnPending = true;
    displayFix({});
    if (!self || generation != m_simulationGeneration)
        return;
    recenter();
}

void MapLocation::setSimulatedFix(const QGeoPositionInfo &fix, bool recordGpxFix)
{
    if (m_simulating && fix.isValid()) {
        const auto generation = m_simulationGeneration;
        const QPointer<MapLocation> self(this);
        // Android records GPX playback but excludes navigation and tunnel estimates.
        if (m_recordGpxSimulation && recordGpxFix && !m_sleeping)
            emit recordingFix(fix);
        if (!self || generation != m_simulationGeneration)
            return;
        displayFix(fix);
    }
}

void MapLocation::setEstimatedFix(const QGeoPositionInfo &fix)
{
    if (!m_simulating && !m_sleeping && !m_waitingForFreshFix && fix.isValid())
        displayFix(fix, true);
}

void MapLocation::clearEstimatedFix()
{
    if (m_estimated)
        displayFix(currentDeviceFix(), false, false);
}

void MapLocation::clearLostFix()
{
    if (m_simulating || m_sleeping)
        return;
    // Keep the last device fix for ordering and history, but do not restore
    // it after a simulation or tunnel estimate until a newer fix arrives.
    invalidateDeviceFix();
    displayFix({}, false, false);
    if (m_following)
        setMessage(tr("Waiting for your location…"), true);
}

void MapLocation::endSimulation()
{
    if (!m_simulating)
        return;
    const auto generation = ++m_simulationGeneration;
    m_simulating = false;
    m_recordGpxSimulation = false;
    const QPointer<MapLocation> self(this);
    unlink();
    if (!self || generation != m_simulationGeneration)
        return;
    displayFix(currentDeviceFix());
}

void MapLocation::connectSource()
{
    connect(m_source, &QGeoPositionInfoSource::positionUpdated, this, [this](const QGeoPositionInfo &fix) {
        // Replaying either side of a pending downgrade must neither cancel
        // its original deadline nor submit either measurement a second time.
        // Compare the entire fix: GeoClue can improve within the same second.
        if (m_fallback.isValid() && (fix == m_deviceFix || fix == m_fallback)) {
            logFix("update", "replay", fix, false);
            return;
        }
        // A provider callback can be older than the display fix. Unlike an
        // explicit lastKnownPosition lookup it is eligible for recording.
        // Do not let a future timestamp prevent later recorder samples.
        if (!m_sleeping && !m_simulating && fix.isValid()
            && fix.timestamp().msecsTo(m_now()) >= -deviceFixClockToleranceMs
            && (!m_waitingForFreshFix || !m_deviceFix.isValid()
                || fix.timestamp() > m_deviceFix.timestamp()))
            emit recordingFix(fix);
        if (acceptFix(fix, "update"))
            emit devicePositionUpdated(fix.coordinate());
    });
    connect(m_source, &QGeoPositionInfoSource::errorOccurred, this, [this](auto error) {
        if (diagnosticEnabled())
            qCInfo(locationDiagnostic).noquote().nospace()
                << "OSMLIN_LOCATION_DIAG {\"event\":\"error\",\"code\":" << int(error) << "}";
        if (m_sleeping)
            return;
        switch (error) {
        case QGeoPositionInfoSource::AccessError:
        case QGeoPositionInfoSource::ClosedError:
        case QGeoPositionInfoSource::UnknownSourceError:
            m_started = false;
            if (m_deviceFix.isValid())
                invalidateDeviceFix();
            if (!m_simulating) {
                unlink();
                displayFix({});
                setMessage(error == QGeoPositionInfoSource::AccessError
                    ? tr("Location access is unavailable. Check location permissions and services.")
                    : tr("The location service is unavailable."));
            }
            emit updatesStopped();
            break;
        case QGeoPositionInfoSource::UpdateTimeoutError:
            if (m_following && !m_fix.isValid())
                setMessage(tr("Waiting for your location…"), true);
            break;
        case QGeoPositionInfoSource::NoError:
            break;
        }
    });
}

bool MapLocation::acceptFix(const QGeoPositionInfo &fix, const char *origin)
{
    if (m_sleeping || !fix.isValid()) {
        logFix(origin, m_sleeping ? "sleeping" : "invalid", fix, false);
        return false;
    }

    // Providers may return a cached position as their first callback even
    // when lastKnownPosition() is empty. Do not display it as current.
    const auto now = m_now();
    const auto ageMs = fix.timestamp().msecsTo(now);
    // A provider timestamp far ahead of the system clock can prevent
    // subsequent valid fixes from passing the timestamp order check.
    const char *rejection = nullptr;
    if (ageMs < -deviceFixClockToleranceMs)
        rejection = "too_far_in_future";
    else if (m_deviceFix.isValid() && fix.timestamp() < m_deviceFix.timestamp())
        rejection = "older";
    else if (ageMs > deviceFixClockToleranceMs)
        rejection = m_deviceFix.isValid() ? "stale" : "stale_initial";
    else if (m_waitingForFreshFix && m_deviceFix.isValid() && fix.timestamp() == m_deviceFix.timestamp())
        rejection = "same_after_wake";
    // GeoClue timestamps can be truncated to whole seconds.
    else if (m_waitingForFreshFix && fix.timestamp().toSecsSinceEpoch() < m_recoveryTime.toSecsSinceEpoch())
        rejection = "before_recovery";
    if (rejection) {
        logFix(origin, rejection, fix, false);
        return false;
    }
    if (!m_waitingForFreshFix && m_deviceFix.isValid() && m_deviceFix.timestamp() <= now
        && m_deviceFix.timestamp().msecsTo(now) < fallbackDelayMs
        && m_deviceFix.timestamp().msecsTo(fix.timestamp()) < fallbackDelayMs
        && deferCoarseFix(m_deviceFix, fix)) {
        if (!m_fallback.isValid() || fix.timestamp() >= m_fallback.timestamp())
            m_fallback = fix;
        scheduleRefresh();
        logFix(origin, "deferred", fix, false);
        return false;
    }
    m_fallback = {};
    m_waitingForFreshFix = false;
    const bool changed = m_deviceFix != fix;
    if (changed) {
        m_deviceFix = fix;
        scheduleRefresh();
        emit deviceFixChanged(fix);
        emit deviceCoordinateChanged();
    }
    const bool displayed = !m_simulating;
    logFix(origin, "accepted", fix, displayed);
    if (displayed)
        displayFix(fix);
    if (changed)
        emit deviceFixProcessed(fix, displayed);
    return true;
}

void MapLocation::displayFix(const QGeoPositionInfo &fix, bool estimated, bool updateNavigation)
{
    const bool changed = m_fix != fix || m_estimated != estimated;
    // Let the active frame finish its notifications and recentering.
    if (!changed && m_displayDepth)
        return;
    if (changed)
        ++m_displayGeneration;
    const auto generation = m_displayGeneration;
    const QPointer<MapLocation> self(this);
    ++m_displayDepth;
    const auto leaveDisplay = qScopeGuard([self] {
        if (self)
            --self->m_displayDepth;
    });
    if (changed && diagnosticEnabled())
        qCInfo(locationDiagnostic).noquote().nospace()
            << "OSMLIN_LOCATION_DIAG {\"event\":\"display\",\"valid\":" << fix.isValid()
            << ",\"estimated\":" << estimated << ",\"simulated\":" << m_simulating << "}";
    m_fix = fix;
    m_estimated = estimated;
    if (changed && updateNavigation)
        emit positionForNavigation(fix, estimated);
    if (!self || generation != m_displayGeneration)
        return;
    if (changed && !estimated && fix.isValid() && fix.hasAttribute(QGeoPositionInfo::GroundSpeed)) {
        const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
        if (std::isfinite(speed) && speed >= 0) {
            const auto now = QDateTime::currentMSecsSinceEpoch();
            while (!m_speedSamples.isEmpty() && m_speedSamples.first().first < now - 60 * 60 * 1000)
                m_speedSamples.removeFirst();
            m_speedSamples.append({now, speed});
        }
    }
    if (fix.isValid()) {
        setMessage({});
        if (!self || generation != m_displayGeneration)
            return;
        if (m_following) {
            const auto minimumZoom = m_returnPending ? 15 : 0;
            m_returnPending = false;
            emit centerRequested(fix.coordinate(), minimumZoom);
            if (!self || generation != m_displayGeneration)
                return;
        }
    }
    if (!changed)
        return;
    const double speed = m_fix.attribute(QGeoPositionInfo::GroundSpeed);
    const bool validSpeed = m_fix.isValid() && std::isfinite(speed) && speed >= 0;
    const bool hadSpeed = std::isfinite(m_displaySpeed);
    const double threshold = m_displaySpeed < 6 ? 0.015 : 0.1;
    if (validSpeed != hadSpeed || (validSpeed && std::abs(speed - m_displaySpeed) > threshold)) {
        m_displaySpeed = validSpeed ? speed : std::numeric_limits<double>::quiet_NaN();
        emit displaySpeedChanged();
        if (!self || generation != m_displayGeneration)
            return;
    }
    emit fixChanged();
}

void MapLocation::setMessage(const QString &message, bool waiting)
{
    if (m_message == message && m_waiting == waiting)
        return;
    m_message = message;
    m_waiting = waiting;
    emit messageChanged();
}
namespace {
float magneticBearingValue(const QGeoCoordinate &origin, const QGeoCoordinate &destination, qint64 now)
{
    // OsmAnd Location.computeDistanceAndBearing: WGS84 Vincenty inverse, 20 iterations.
    constexpr double rad = 3.14159265358979323846 / 180.0;
    constexpr double f = (6378137.0 - 6356752.3142) / 6378137.0;
    const double u1 = std::atan((1 - f) * std::tan(origin.latitude() * rad));
    const double u2 = std::atan((1 - f) * std::tan(destination.latitude() * rad));
    const double cu1 = std::cos(u1), cu2 = std::cos(u2), su1 = std::sin(u1), su2 = std::sin(u2);
    const double l = (destination.longitude() - origin.longitude()) * rad;
    double lambda = l, sinLambda = 0, cosLambda = 0;
    for (int i = 0; i < 20; ++i) {
        const double previous = lambda;
        sinLambda = std::sin(lambda);
        cosLambda = std::cos(lambda);
        const double x = cu2 * sinLambda, y = cu1 * su2 - su1 * cu2 * cosLambda;
        const double sinSigma = std::sqrt(x * x + y * y);
        const double cosSigma = su1 * su2 + cu1 * cu2 * cosLambda;
        const double sigma = std::atan2(sinSigma, cosSigma);
        const double sinAlpha = sinSigma == 0 ? 0 : cu1 * cu2 * sinLambda / sinSigma;
        const double cosSqAlpha = 1 - sinAlpha * sinAlpha;
        const double cos2sm = cosSqAlpha == 0 ? 0 : cosSigma - 2 * su1 * su2 / cosSqAlpha;
        const double c = f / 16 * cosSqAlpha * (4 + f * (4 - 3 * cosSqAlpha));
        lambda = l + (1 - c) * f * sinAlpha
            * (sigma + c * sinSigma * (cos2sm + c * cosSigma * (-1 + 2 * cos2sm * cos2sm)));
        if (std::abs((lambda - previous) / lambda) < 1e-12)
            break;
    }
    float trueBearing = static_cast<float>(std::atan2(cu2 * sinLambda, cu1 * su2 - su1 * cu2 * cosLambda));
    trueBearing = static_cast<float>(trueBearing * (180.0 / 3.14159265358979323846));
    // Android constructs a destination Location with no altitude: getAltitude() returns zero.
    const auto field = AndroidGeomagneticField::calculate(float(destination.latitude()),
                                                           float(destination.longitude()), 0.0f, now);
    return trueBearing - field.declination();
}
}

double MapLocation::magneticBearing(const QGeoCoordinate &origin, const QGeoCoordinate &destination, qint64 now) const
{
    if (!origin.isValid() || !destination.isValid())
        return std::numeric_limits<double>::quiet_NaN();
    return static_cast<int>(magneticBearingValue(origin, destination, now));
}

double MapLocation::relativeBearing(const QGeoCoordinate &destination, double compassHeading, qint64 now) const
{
    const auto origin = m_fix.coordinate();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    if (!m_fix.isValid() || !origin.isValid() || !destination.isValid())
        return nan;
    const auto course = m_fix.attribute(QGeoPositionInfo::Direction);
    const bool hasCourse = m_fix.hasAttribute(QGeoPositionInfo::Direction) && std::isfinite(course) && course >= 0;
    const auto speed = m_fix.attribute(QGeoPositionInfo::GroundSpeed);
    // Android Location.getSpeed() returns zero when speed is absent.
    const double currentSpeed = m_fix.hasAttribute(QGeoPositionInfo::GroundSpeed) && std::isfinite(speed) && speed >= 0 ? speed : 0;
    double heading = nan;
    if (std::isfinite(compassHeading) && (currentSpeed < 1.0 || !hasCourse))
        heading = compassHeading;
    else if (hasCourse) {
        const auto altitude = origin.altitude();
        const auto field = AndroidGeomagneticField::calculate(float(origin.latitude()), float(origin.longitude()),
                                                               std::isfinite(altitude) ? float(altitude) : 0.0f, now);
        heading = course - field.declination();
    }
    if (!std::isfinite(heading))
        return nan;
    // Unlike a single adjustment, modulo also handles the full combination of
    // signed initial bearing, declination and a compass heading near 360 degrees.
    double relative = std::fmod(magneticBearingValue(origin, destination, now) - heading, 360.0);
    if (relative > 180)
        relative -= 360;
    else if (relative < -180)
        relative += 360;
    return static_cast<int>(relative);
}
