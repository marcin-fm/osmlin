#include "routing/RouteAlarm.h"

#include <QCoreApplication>
#include <QtTest>

class RouteAlarmTest final : public QObject {
    Q_OBJECT

private slots:
    void classifiesSupportedPointAlarms();
    void rejectsUnrecognizedTagValuePairs();
    void excludesTrafficCalmingIslands();
    void providesAlarmNames();
};

void RouteAlarmTest::classifiesSupportedPointAlarms()
{
    using RouteProvider::AlarmType;

    const struct {
        std::string_view tag;
        std::string_view value;
        AlarmType expected;
    } cases[] {
        {"highway", "speed_camera", AlarmType::SpeedCamera},
        {"highway", "stop", AlarmType::Stop},
        {"enforcement", "traffic_signals", AlarmType::RedLightCamera},
        {"barrier", "toll_booth", AlarmType::TollBooth},
        {"barrier", "border_control", AlarmType::BorderControl},
        {"railway", "level_crossing", AlarmType::RailwayCrossing},
        {"crossing", "uncontrolled", AlarmType::PedestrianCrossing},
        {"hazard", "", AlarmType::Hazard},
        {"hazard", "animal_crossing", AlarmType::Hazard},
        {"traffic_calming", "hump", AlarmType::TrafficCalming},
        {"traffic_calming", "", AlarmType::TrafficCalming},
    };

    for (const auto &test : cases) {
        const auto actual = RouteProvider::pointAlarm(test.tag, test.value);
        QVERIFY2(actual.has_value(), test.tag.data());
        QCOMPARE(*actual, test.expected);
    }
}

void RouteAlarmTest::rejectsUnrecognizedTagValuePairs()
{
    const std::pair<std::string_view, std::string_view> cases[] {
        {"highway", "traffic_signals"},
        {"enforcement", "speed_camera"},
        {"barrier", "stop"},
        {"railway", "crossing"},
        {"crossing", "traffic_signals"},
        {"unknown", "speed_camera"},
        {"Hazard", ""},
        {"", "uncontrolled"},
    };

    for (const auto &[tag, value] : cases)
        QVERIFY(!RouteProvider::pointAlarm(tag, value).has_value());
}

void RouteAlarmTest::excludesTrafficCalmingIslands()
{
    const std::string_view excluded[] {"island", "choked_island", "painted_island"};
    for (const auto value : excluded)
        QVERIFY(!RouteProvider::pointAlarm("traffic_calming", value).has_value());

    QCOMPARE(RouteProvider::pointAlarm("traffic_calming", "table"),
             RouteProvider::AlarmType::TrafficCalming);
}

void RouteAlarmTest::providesAlarmNames()
{
    using RouteProvider::AlarmType;
    const struct {
        AlarmType type;
        QString expected;
    } cases[] {
        {AlarmType::SpeedCamera, "Speed camera"},
        {AlarmType::Stop, "Stop sign"},
        {AlarmType::RedLightCamera, "Red light camera"},
        {AlarmType::TollBooth, "Toll booth"},
        {AlarmType::BorderControl, "Border control"},
        {AlarmType::TrafficCalming, "Traffic calming"},
        {AlarmType::Hazard, "Hazard"},
        {AlarmType::RailwayCrossing, "Railway crossing"},
        {AlarmType::PedestrianCrossing, "Pedestrian crossing"},
        {AlarmType::Tunnel, "Tunnel"},
    };

    for (const auto &[type, expected] : cases)
        QCOMPARE(RouteProvider::alarmName(type), expected);
}

QTEST_GUILESS_MAIN(RouteAlarmTest)
#include "RouteAlarmTest.moc"
