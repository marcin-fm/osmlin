#pragma once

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

std::optional<AlarmType> pointAlarm(std::string_view tag, std::string_view value);
QString alarmName(AlarmType alarm);

}
