#include "MapActionTest.h"
#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapActionTest::appliesLatestProfileAfterReentrantAutoFollowChange()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), true));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(planner);

    bool changedProfileDuringAutoFollowUpdate = false;
    connect(planner, &RoutePlanner::autoFollowDelayChanged, &profiles, [&] {
        if (!changedProfileDuringAutoFollowUpdate && profiles.active() == QStringLiteral("car")) {
            changedProfileDuringAutoFollowUpdate = true;
            profiles.setActive(QStringLiteral("bicycle"));
        }
    });

    profiles.setActive(QStringLiteral("car"));

    QVERIFY(changedProfileDuringAutoFollowUpdate);
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
    QCOMPARE(planner->autoFollowProfile(), QStringLiteral("bicycle"));
    QCOMPARE(planner->selectedApplicationProfile(), QStringLiteral("bicycle"));
}
