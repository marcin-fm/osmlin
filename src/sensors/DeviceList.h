#pragma once

#include <QBluetoothDeviceInfo>
#include <QHash>
#include <QVariant>

#include <algorithm>

inline QVariantList sensorDeviceList(const QHash<QString, QBluetoothDeviceInfo> &devices)
{
    auto addresses = devices.keys();
    std::sort(addresses.begin(), addresses.end(), [&devices](const QString &a, const QString &b) {
        const auto order = devices.value(a).name().localeAwareCompare(devices.value(b).name());
        return order == 0 ? a < b : order < 0;
    });
    QVariantList result;
    for (const auto &address : addresses) {
        result.append(QVariantMap{
            {QStringLiteral("address"), address},
            {QStringLiteral("name"), devices.value(address).name()},
        });
    }
    return result;
}
