#include <OsmAndCore/QtExtensions.h>

#include "mapview/settings/scenarios/SettingsScenariosTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "routing/RoutePlanner.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void SettingsScenariosTest::routesDashboardHistoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDashboardEntry(QStringLiteral("menu"));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    const QPointF destination(24.159547, 56.92607);
    QVERIFY(history.record(QStringLiteral("Riga"), QStringLiteral("Latvia"), destination));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("startupMaps"), QVariantList{testMap()}},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    QVERIFY(planner->accessibilityDestination() != QGeoCoordinate(destination.y(), destination.x()));
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("dashboardHistoryDirections") && item("dashboardHistoryDirections")->isVisible()
                && item("dashboardHistoryDirections")->isEnabled());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(!window->grabWindow().isNull());
    auto *button = item("dashboardHistoryDirections");
    QVERIFY(button);
    QPointF center;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(button, center)
                && window->contentItem()->contains(center));
    QSignalSpy clicked(button, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_VERIFY(!item("dashboardPage") || !item("dashboardPage")->isVisible());
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(56.92607, 24.159547));
}
