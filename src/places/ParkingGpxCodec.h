#pragma once

#include <QDateTime>
#include <QMultiHash>
#include <QVariant>

// Android FavouritePoint.fromWpt treats creation_date as a legacy pickup_date.
namespace ParkingGpxCodec {
inline QDateTime pickup(const QMultiHash<QString, QVariant> &extensions)
{
    const auto key = extensions.contains(QStringLiteral("pickup_date"))
        ? QStringLiteral("pickup_date") : QStringLiteral("creation_date");
    const auto date = QDateTime::fromString(extensions.value(key).toString(), Qt::ISODate);
    return date.isValid() && date.toMSecsSinceEpoch() > 0 ? date : QDateTime();
}

inline bool calendarEvent(const QMultiHash<QString, QVariant> &extensions)
{
    return extensions.value(QStringLiteral("calendar_event")).toString()
        .compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
}
}
