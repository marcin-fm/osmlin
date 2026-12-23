#include "ParkingReminderIcs.h"

#include <QCryptographicHash>

namespace ParkingReminderIcs {

namespace {

QByteArray calendarTime(const QDateTime &date)
{
    return date.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'")).toLatin1();
}

QByteArray escapedSummary(const QString &summary)
{
    auto encoded = summary.toUtf8();
    encoded.replace("\\", "\\\\").replace(",", "\\,").replace(";", "\\;")
        .replace("\r\n", "\\n").replace("\r", "\\n").replace("\n", "\\n");
    return encoded;
}

}

QByteArray encode(const QDateTime &started, const QDateTime &pickup,
                  const QPointF &location, const QString &summary,
                  const QDateTime &createdAt)
{
    const auto coordinates = QByteArray::number(location.y(), 'f', 7) + ';'
        + QByteArray::number(location.x(), 'f', 7);
    const auto uid = QCryptographicHash::hash(
        QByteArray::number(started.toMSecsSinceEpoch()) + ':' + calendarTime(pickup) + ':' + coordinates,
        QCryptographicHash::Sha256).toHex().left(32) + "@osmlin";
    const auto description = escapedSummary(summary);

    return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//osmlin//Parking//EN\r\n"
        "BEGIN:VEVENT\r\nUID:" + uid + "\r\nDTSTAMP:" + calendarTime(createdAt)
        + "\r\nDTSTART:" + calendarTime(pickup)
        + "\r\nDTEND:" + calendarTime(pickup.addSecs(3600))
        + "\r\nGEO:" + coordinates + "\r\nSUMMARY:" + description
        + "\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\nDESCRIPTION:" + description
        + "\r\nEND:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
}

}
