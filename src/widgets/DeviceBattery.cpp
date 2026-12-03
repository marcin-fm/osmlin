#include "DeviceBattery.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <cmath>

DeviceBattery::Reading DeviceBattery::readProperties(const QVariantMap &properties)
{
    bool valid = false;
    const auto value = properties.value(QStringLiteral("Percentage")).toDouble(&valid);
    if (!properties.value(QStringLiteral("IsPresent")).toBool() || !valid
        || !std::isfinite(value) || value < 0 || value > 100)
        return {};
    // UPower reports state 1 while charging and 4 when fully charged.
    const auto state = properties.value(QStringLiteral("State")).toUInt();
    return {qRound(value), state == 1 || state == 4};
}

void DeviceBattery::refresh()
{
    if (m_checked.isValid() && !m_checked.hasExpired(30000))
        return;
    m_checked.start();
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UPower"),
        QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    request << QStringLiteral("org.freedesktop.UPower.Device");
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 3000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
        const QDBusPendingReply<QVariantMap> reply = *pending;
        pending->deleteLater();
        const auto reading = reply.isError() ? Reading{} : readProperties(reply.value());
        if (reading.percentage != m_reading.percentage || reading.charging != m_reading.charging) {
            m_reading = reading;
            emit readingChanged();
        }
    });
}
