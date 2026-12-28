#include "SpokenManeuverTest.h"
#include "MapViewTest.h"
#include "routing/announcements/RouteAnnouncements.h"

#include <QtTest>

void MapViewTest::timesSpokenManeuvers()
{
    using Prompt = RouteAnnouncements;
    const auto car = QStringLiteral("car");
    const auto bicycle = QStringLiteral("bicycle");
    const auto pedestrian = QStringLiteral("pedestrian");
    RouteAnnouncements voice;
    QCOMPARE(voice.update(0, 1700, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 1550, 12.5, car, false), Prompt::Continue);
    QCOMPARE(voice.update(0, 1400, 12.5, car, false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 1350, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 500, 25, car, false), Prompt::Approach);
    QCOMPARE(voice.update(0, 170, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 50, 2.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 15, 2.5, car, false), Prompt::Now);
    QCOMPARE(voice.update(0, 8, 2.5, car, false), Prompt::None);
    QCOMPARE(voice.update(1, 1200, 12.5, car, true), Prompt::None);
    QCOMPARE(voice.update(1, 210, 12.5, car, true), Prompt::Approach);

    voice.reset();
    QCOMPARE(voice.update(0, 300, 2.77, bicycle, false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 45, 2.77, bicycle, false), Prompt::Approach);
    QCOMPARE(voice.update(0, 12, 2.77, bicycle, false), Prompt::Now);

    voice.reset();
    QCOMPARE(voice.update(0, 113, 1.11, pedestrian, false), Prompt::None);
    QCOMPARE(voice.update(0, 15, 1.11, pedestrian, false), Prompt::None);
    QCOMPARE(voice.update(0, 10, 1.11, pedestrian, false), Prompt::Now);
}

void SpokenManeuverTest::includesFollowingTurnAtSpeedThreshold()
{
    using Prompt = RouteAnnouncements;
    const auto car = QStringLiteral("car");
    QVERIFY(Prompt::includesFollowingTurn(Prompt::Now, 187, 25, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Now, 188, 25, car));
    QVERIFY(Prompt::includesFollowingTurn(Prompt::Approach, 374, 25, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Approach, 374, 12.5, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Prepare, 1, 25, car));
}

void SpokenManeuverTest::scalesManeuverTiming()
{
    using Prompt = RouteAnnouncements;
    const auto car = QStringLiteral("car");
    const auto pedestrian = QStringLiteral("pedestrian");
    RouteAnnouncements voice;
    QCOMPARE(voice.update(0, 100, 12.5, car, false, 1.5), Prompt::Now);
    voice.reset();
    QVERIFY(voice.update(0, 100, 12.5, car, false, 0.5) != Prompt::Now);
    voice.reset();
    QCOMPARE(voice.update(0, 10, 1.11, pedestrian, false, 0.5), Prompt::None);
    QCOMPARE(voice.update(0, 6, 1.11, pedestrian, false, 0.5), Prompt::Now);
    voice.reset();
    QCOMPARE(voice.update(0, 10, 0.5, pedestrian, false, 0.5), Prompt::Now);
}

void SpokenManeuverTest::timesAircraftPrompts()
{
    using Prompt = RouteAnnouncements;
    RouteAnnouncements voice;
    QCOMPARE(voice.update(0, 60001, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 55000, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 22999, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    voice.reset();
    QCOMPARE(voice.update(0, 50000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 49000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    voice.reset();
    QCOMPARE(voice.update(0, 60100, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 58099, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 57000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    voice.reset();
    QCOMPARE(voice.update(0, 70000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 67999, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
}
