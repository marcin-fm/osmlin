#include "MapLocation.h"

#include <QGeoPositionInfoSource>
#include <QDateTime>

#include <cmath>

MapLocation::MapLocation(QGeoPositionInfoSource *source, QObject *parent)
    : QObject(parent), m_source(source)
{
    if (m_source) {
        m_source->setParent(this);
        connectSource();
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
    if (!m_following) {
        m_following = true;
        m_returnPending = true;
        emit followingChanged();
        if (m_fix.isValid()) {
            m_returnPending = false;
            emit centerRequested(m_fix.coordinate(), 15);
        } else {
            setMessage(tr("Waiting for your location…"));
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
            setMessage(tr("No location service is available."));
            return false;
        }
        connectSource();
    }
    if (!m_started) {
        // Request the best available fix while retaining non-satellite fallback.
        // In Qt's GeoClue backend an unset preference requests no accuracy.
        m_source->setPreferredPositioningMethods(QGeoPositionInfoSource::AllPositioningMethods);
        if (!m_fix.isValid() && !m_waitingForFreshFix)
            acceptFix(m_source->lastKnownPosition());
        m_started = true;
        if (!m_fix.isValid())
            setMessage(tr("Waiting for your location…"));
        m_source->startUpdates();
    }
    return m_started;
}

void MapLocation::prepareForSleep(bool sleeping)
{
    if (m_sleeping == sleeping)
        return;
    m_sleeping = sleeping;
    if (!sleeping) {
        if (m_restartOnWake) {
            m_restartOnWake = false;
            if (!startUpdates())
                emit updatesStopped();
        }
        return;
    }

    m_restartOnWake = m_started;
    m_waitingForFreshFix = true;
    if (m_started) {
        m_started = false;
        m_source->stopUpdates();
    }
    if (!m_simulating) {
        displayFix({});
        if (m_following)
            setMessage(tr("Waiting for your location…"));
    }
    emit suspending();
}

void MapLocation::unlink()
{
    if (!m_following)
        return;
    m_following = false;
    m_returnPending = false;
    setMessage({});
    emit followingChanged();
}

void MapLocation::beginSimulation()
{
    m_simulating = true;
    m_returnPending = true;
    displayFix({});
    recenter();
}

void MapLocation::setSimulatedFix(const QGeoPositionInfo &fix)
{
    if (m_simulating && fix.isValid())
        displayFix(fix);
}

void MapLocation::setEstimatedFix(const QGeoPositionInfo &fix)
{
    if (!m_simulating && !m_sleeping && !m_waitingForFreshFix && fix.isValid())
        displayFix(fix, true);
}

void MapLocation::clearEstimatedFix()
{
    if (m_estimated)
        displayFix(m_sleeping || m_waitingForFreshFix ? QGeoPositionInfo() : m_deviceFix, false, false);
}

void MapLocation::endSimulation()
{
    if (!m_simulating)
        return;
    m_simulating = false;
    unlink();
    displayFix(m_sleeping || m_waitingForFreshFix ? QGeoPositionInfo() : m_deviceFix);
}

void MapLocation::connectSource()
{
    connect(m_source, &QGeoPositionInfoSource::positionUpdated, this, [this](const QGeoPositionInfo &fix) {
        if (acceptFix(fix))
            emit devicePositionUpdated(fix.coordinate());
    });
    connect(m_source, &QGeoPositionInfoSource::errorOccurred, this, [this](auto error) {
        if (m_sleeping)
            return;
        switch (error) {
        case QGeoPositionInfoSource::AccessError:
        case QGeoPositionInfoSource::ClosedError:
        case QGeoPositionInfoSource::UnknownSourceError:
            m_started = false;
            if (!m_simulating) {
                unlink();
                setMessage(error == QGeoPositionInfoSource::AccessError
                    ? tr("Location access is unavailable. Check location permissions and services.")
                    : tr("The location service is unavailable."));
            }
            emit updatesStopped();
            break;
        case QGeoPositionInfoSource::UpdateTimeoutError:
            if (m_following && !m_fix.isValid())
                setMessage(tr("Waiting for your location…"));
            break;
        case QGeoPositionInfoSource::NoError:
            break;
        }
    });
}

bool MapLocation::acceptFix(const QGeoPositionInfo &fix)
{
    // Providers may return a cached position as their first callback even
    // when lastKnownPosition() is empty. Do not display it as current.
    constexpr qint64 initialFixMaxAgeMs = 20 * 60 * 1000;
    if (m_sleeping || !fix.isValid()
        || (!m_deviceFix.isValid()
            && fix.timestamp().msecsTo(QDateTime::currentDateTimeUtc()) > initialFixMaxAgeMs)
        || (m_deviceFix.isValid() && fix.timestamp() < m_deviceFix.timestamp())
        || (m_waitingForFreshFix && m_deviceFix.isValid() && fix.timestamp() == m_deviceFix.timestamp()))
        return false;
    m_waitingForFreshFix = false;
    const bool changed = m_deviceFix != fix;
    if (changed) {
        m_deviceFix = fix;
        emit deviceFixChanged(fix);
    }
    const bool displayed = !m_simulating;
    if (displayed)
        displayFix(fix);
    if (changed)
        emit deviceFixProcessed(fix, displayed);
    return true;
}

void MapLocation::displayFix(const QGeoPositionInfo &fix, bool estimated, bool updateNavigation)
{
    const bool changed = m_fix != fix || m_estimated != estimated;
    m_fix = fix;
    m_estimated = estimated;
    if (changed && updateNavigation)
        emit positionForNavigation(fix, estimated);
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
        if (m_following) {
            const auto minimumZoom = m_returnPending ? 15 : 0;
            m_returnPending = false;
            emit centerRequested(fix.coordinate(), minimumZoom);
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
    }
    emit fixChanged();
}

void MapLocation::setMessage(const QString &message)
{
    if (m_message == message)
        return;
    m_message = message;
    emit messageChanged();
}
