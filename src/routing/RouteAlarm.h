#pragma once

#include <QList>
#include <QPointF>
#include <QSet>
#include <QString>
#include <optional>
#include <string_view>

namespace RouteProvider {

enum class AlarmType {
    SpeedCamera, Stop, RedLightCamera, TollBooth, BorderControl,
    TrafficCalming, Hazard, RailwayCrossing, PedestrianCrossing, Tunnel
};

struct Alarm {
    AlarmType type;
    qsizetype first;
    qsizetype last;
    double length = 0;
    bool terminalTunnel = false;
    bool operator==(const Alarm &other) const
    {
        return type == other.type && first == other.first && last == other.last && length == other.length
            && terminalTunnel == other.terminalTunnel;
    }
};

// Keep shared snapshots so a replacement or a write detaching either list
// invalidates the indexes, even when both routes have the same lengths.
struct AlarmIndex {
    QList<QPointF> points;
    QList<Alarm> alarms;
    QSet<qsizetype> duplicates;
};

std::optional<AlarmType> pointAlarm(std::string_view tag, std::string_view value);
QString alarmName(AlarmType alarm);

}
