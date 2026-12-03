#include "places/ParkingGpxCodec.h"

#include <QCoreApplication>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto pickup = QStringLiteral("2026-10-27T03:05:33Z");
    QMultiHash<QString, QVariant> extensions{{QStringLiteral("creation_date"), pickup},
                                             {QStringLiteral("calendar_event"), QStringLiteral("TrUe")}};
    if (ParkingGpxCodec::pickup(extensions).toMSecsSinceEpoch() != 1793070333000LL
        || !ParkingGpxCodec::calendarEvent(extensions))
        return 1;
    extensions.insert(QStringLiteral("pickup_date"), QStringLiteral("2026-10-27T04:05:33+01:00"));
    if (ParkingGpxCodec::pickup(extensions).toMSecsSinceEpoch() != 1793070333000LL)
        return 2;
    extensions.insert(QStringLiteral("pickup_date"), QString());
    if (ParkingGpxCodec::pickup(extensions).isValid())
        return 3;
    extensions.insert(QStringLiteral("pickup_date"), QStringLiteral("invalid"));
    if (ParkingGpxCodec::pickup(extensions).isValid())
        return 4;
    extensions.insert(QStringLiteral("pickup_date"), QStringLiteral("1969-12-31T23:59:59Z"));
    extensions.insert(QStringLiteral("calendar_event"), QStringLiteral("false"));
    if (ParkingGpxCodec::pickup(extensions).isValid() || ParkingGpxCodec::calendarEvent(extensions))
        return 5;
    return 0;
}
