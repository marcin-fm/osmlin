#include "places/ParkingGpxCodec.h"
#include "places/ParkingReminderIcs.h"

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

    const auto started = QDateTime::fromString(QStringLiteral("2026-10-27T02:05:33Z"), Qt::ISODate);
    const auto event = ParkingReminderIcs::encode(
        started, QDateTime::fromString(pickup, Qt::ISODate), QPointF(9.52099, 47.13821),
        QStringLiteral("Pick up, car; safely\\soon\nnow"),
        QDateTime::fromString(QStringLiteral("2026-10-27T01:00:00Z"), Qt::ISODate));
    const QByteArray expected = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//osmlin//Parking//EN\r\n"
        "BEGIN:VEVENT\r\nUID:264693c36c5db548a26ea18d3939f309@osmlin\r\n"
        "DTSTAMP:20261027T010000Z\r\nDTSTART:20261027T030533Z\r\nDTEND:20261027T040533Z\r\n"
        "GEO:47.1382100;9.5209900\r\nSUMMARY:Pick up\\, car\\; safely\\\\soon\\nnow\r\n"
        "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\n"
        "DESCRIPTION:Pick up\\, car\\; safely\\\\soon\\nnow\r\n"
        "END:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    if (event != expected)
        return 6;
    return 0;
}
