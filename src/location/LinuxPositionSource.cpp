#include "LinuxPositionSource.h"
#include "LocationSession.h"

#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QTimeZone>
#include <cmath>
#include <limits>
#include <time.h>

namespace {
qint64 suspendedMilliseconds()
{
    // BOOTTIME includes suspend, MONOTONIC excludes it. Bracket the
    // sample so preemption cannot look like a suspension.
    const auto read = [](clockid_t clock) -> qint64 {
        timespec t{};
        if (clock_gettime(clock, &t) != 0)
            return -1;
        return qint64(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
    };
    const auto before = read(CLOCK_MONOTONIC);
    const auto boot = read(CLOCK_BOOTTIME);
    const auto after = read(CLOCK_MONOTONIC);
    if (before < 0 || boot < before || after < before || after - before > 10)
        return -1;
    return boot - before;
}
}

LinuxPositionSource::LinuxPositionSource(bool portal, std::function<qint64()> suspendedMs)
    : QGeoPositionInfoSource(nullptr), m_portal(portal),
      m_suspendedMs(suspendedMs ? std::move(suspendedMs) : suspendedMilliseconds)
{
    // Flatpak filters login1. Detect resume even when the old portal
    // session has gone silent. Check before forwarding queued events too.
    m_check.setInterval(2000);
    connect(&m_check, &QTimer::timeout, this, &LinuxPositionSource::detectResume);
}

bool LinuxPositionSource::detectResume()
{
    if (!m_portal || !m_session)
        return false;
    const auto now = m_suspendedMs();
    if (now < 0)
        return false;
    if (m_baseline < 0)
        m_baseline = now;
    if (now - m_baseline < 100)
        return false;
    m_baseline = now;
    emit resumed();
    return true;
}

LinuxPositionSource::~LinuxPositionSource()
{
    stopUpdates();
}

void LinuxPositionSource::startUpdates()
{
    if (m_session)
        return;
    m_error = NoError;
    m_session = m_portal ? portalLocationSession(this) : nativeLocationSession(this);
    if (m_portal) {
        m_baseline = m_suspendedMs();
        m_check.start();
    }
    connect(m_session, &LocationSession::position, this, [this](const QGeoPositionInfo &fix) {
        if (!detectResume())
            emit positionUpdated(fix);
    });
    connect(m_session, &LocationSession::failed, this, [this](Error error) {
        if (error != AccessError && detectResume())
            return;
        stopUpdates();
        m_error = error;
        emit errorOccurred(error);
    });
    m_session->start();
}

void LinuxPositionSource::stopUpdates()
{
    if (!m_session)
        return;
    m_check.stop();
    m_session->disconnect(this);
    m_session->close();
    m_session->deleteLater();
    m_session = nullptr;
}

void LinuxPositionSource::requestUpdate(int)
{
    // MapLocation uses continuous updates only.
    m_error = UpdateTimeoutError;
    emit errorOccurred(m_error);
}

LocationSession::LocationSession(QDBusConnection connection, QString name, QObject *parent)
    : QObject(parent), bus(connection), service(std::move(name))
{
    auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &previous, const QString &) {
        if (!previous.isEmpty()) {
            stopped = true; // Handles belong to the departed owner only.
            emit failed(QGeoPositionInfoSource::ClosedError);
        }
    });
}

void LocationSession::call(const QString &path, const QString &interface, const QString &method,
                           const QVariantList &args, Reply reply)
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, reply](auto *completed) {
        completed->deleteLater();
        if (stopped)
            return;
        if (completed->isError()) {
            const auto error = completed->error();
            emit failed(error.type() == QDBusError::AccessDenied || error.name().endsWith(".NotAllowed")
                        ? QGeoPositionInfoSource::AccessError : QGeoPositionInfoSource::ClosedError);
            return;
        }
        reply(completed->reply());
    });
}

void LocationSession::send(const QString &path, const QString &interface, const QString &method,
                           const QVariantList &args)
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setAutoStartService(false);
    message.setArguments(args);
    bus.send(message);
}

void LocationSession::receive(const QVariantMap &properties)
{
    const auto number = [&](const char *key) {
        const auto value = properties.value(QLatin1String(key));
        return value.typeId() == QMetaType::Double ? value.toDouble() : qQNaN();
    };
    const auto value = properties.value("Timestamp");
    if (value.metaType() != QMetaType::fromType<QDBusArgument>())
        return;
    const auto timestamp = value.value<QDBusArgument>();
    if (timestamp.currentSignature() != "(tt)")
        return;
    quint64 seconds, micros;
    timestamp.beginStructure();
    timestamp >> seconds >> micros;
    timestamp.endStructure();
    if (!seconds || seconds > quint64(std::numeric_limits<qint64>::max() - 999) / 1000 || micros >= 1000000)
        return;
    const auto time = QDateTime::fromMSecsSinceEpoch(seconds * 1000 + micros / 1000, QTimeZone::UTC);
    QGeoCoordinate coordinate(number("Latitude"), number("Longitude"));
    const double altitude = number("Altitude");
    if (std::isfinite(altitude) && altitude != std::numeric_limits<double>::lowest())
        coordinate.setAltitude(altitude);
    const double accuracy = number("Accuracy");
    if (!coordinate.isValid() || !std::isfinite(accuracy) || accuracy < 0)
        return;
    QGeoPositionInfo fix(coordinate, time);
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, accuracy);
    const double speed = number("Speed"), heading = number("Heading");
    if (std::isfinite(speed) && speed >= 0)
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
    if (heading >= 0 && heading < 360)
        fix.setAttribute(QGeoPositionInfo::Direction, heading);
    // An initial update may precede the Start reply or portal Response.
    if (ready)
        emit position(fix);
    else
        pending = fix;
}

void LocationSession::authorized()
{
    ready = true;
    if (pending.isValid())
        emit position(pending);
}
