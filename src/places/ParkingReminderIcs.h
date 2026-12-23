#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QPointF>
#include <QString>

namespace ParkingReminderIcs {

QByteArray encode(const QDateTime &started, const QDateTime &pickup,
                  const QPointF &location, const QString &summary,
                  const QDateTime &createdAt);

}
