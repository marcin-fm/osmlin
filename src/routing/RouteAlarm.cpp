#include "RouteAlarm.h"

#include <QCoreApplication>

namespace RouteProvider {

std::optional<AlarmType> pointAlarm(std::string_view tag, std::string_view value)
{
    using Type = AlarmType;
    static constexpr struct {
        std::string_view tag;
        std::string_view value;
        Type type;
    } rules[] = {
        {"highway", "speed_camera", Type::SpeedCamera},
        {"highway", "stop", Type::Stop},
        {"enforcement", "traffic_signals", Type::RedLightCamera},
        {"barrier", "toll_booth", Type::TollBooth},
        {"barrier", "border_control", Type::BorderControl},
        {"railway", "level_crossing", Type::RailwayCrossing},
        {"crossing", "uncontrolled", Type::PedestrianCrossing}
    };
    for (const auto &rule : rules) {
        if (tag == rule.tag && value == rule.value)
            return rule.type;
    }
    if (tag == "hazard")
        return Type::Hazard;
    if (tag == "traffic_calming" && value != "island" && value != "choked_island" && value != "painted_island")
        return Type::TrafficCalming;
    return std::nullopt;
}

QString alarmName(AlarmType alarm)
{
    switch (alarm) {
    case AlarmType::SpeedCamera: return QCoreApplication::translate("RouteAlarm", "Speed camera");
    case AlarmType::Stop: return QCoreApplication::translate("RouteAlarm", "Stop sign");
    case AlarmType::RedLightCamera: return QCoreApplication::translate("RouteAlarm", "Red light camera");
    case AlarmType::TollBooth: return QCoreApplication::translate("RouteAlarm", "Toll booth");
    case AlarmType::BorderControl: return QCoreApplication::translate("RouteAlarm", "Border control");
    case AlarmType::TrafficCalming: return QCoreApplication::translate("RouteAlarm", "Traffic calming");
    case AlarmType::Hazard: return QCoreApplication::translate("RouteAlarm", "Hazard");
    case AlarmType::RailwayCrossing: return QCoreApplication::translate("RouteAlarm", "Railway crossing");
    case AlarmType::PedestrianCrossing: return QCoreApplication::translate("RouteAlarm", "Pedestrian crossing");
    case AlarmType::Tunnel: return QCoreApplication::translate("RouteAlarm", "Tunnel");
    }
    Q_UNREACHABLE_RETURN(QString{});
}

}
