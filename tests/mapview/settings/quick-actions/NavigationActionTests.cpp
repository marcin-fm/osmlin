#include "mapview/settings/MapActionTest.h"
#include "mapview/CheckedTouch.h"
#include "routing/RoutePlanner.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapActionTest::firstIntermediateActionCreatesMissingDestination()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("navAddFirstIntermediate")));
    profiles.setNavigationQuickActionManual(QStringLiteral("nav.intermediate.add"), false);
    QVERIFY(!profiles.navigationQuickActionManual(QStringLiteral("nav.intermediate.add")));
    QVERIFY(profiles.navigationQuickActionManual(QStringLiteral("navAddFirstIntermediate")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *planner = map->routePlanner();
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    const QPointF originalCenter = map->center();
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    const auto action = [&] { return item("quickActionRun-navAddFirstIntermediate"); };
    QTRY_VERIFY(action() && action()->isVisible() && action()->isEnabled());
    const auto originalState = planner->state();
    const auto originalHasDestination = planner->hasDestination();
    const auto originalStops = planner->stops();
    QVERIFY(CheckedTouch::tapControl(window, touch, action()));
    auto *confirm = item("navigationPointConfirm");
    QTRY_VERIFY(confirm && confirm->isVisible() && confirm->isEnabled());
    QCOMPARE(window->property("navigationPointAction").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(!planner->hasDestination());
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    auto *cancel = item("navigationPointCancel");
    QTRY_VERIFY(cancel && cancel->isVisible() && cancel->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel));
    QTRY_VERIFY(!cancel->isVisible());
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QCOMPARE(planner->state(), originalState);
    QCOMPARE(planner->hasDestination(), originalHasDestination);
    QCOMPARE(planner->stops(), originalStops);

    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    QTRY_VERIFY(action() && action()->isVisible() && action()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, action()));
    QTRY_VERIFY(confirm && confirm->isVisible() && confirm->isEnabled());
    QCOMPARE(window->property("navigationPointAction").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(!planner->hasDestination());
    QCOMPARE(planner->state(), RoutePlanner::Idle);

    const QPointF target(0.03, 0.01);
    map->showPlace(target);
    QTRY_VERIFY((map->center() - target).manhattanLength() < 0.00001);
    const QPointF confirmationCenter = map->center();
    QVERIFY(confirmationCenter != originalCenter);
    QVERIFY(CheckedTouch::tapControl(window, touch, confirm));

    QTRY_VERIFY(planner->hasDestination());
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(confirmationCenter.y(), confirmationCenter.x()));
    QVERIFY(planner->stops().isEmpty());
}

void MapActionTest::transitNavigationConfirmationAvailability()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(RouteProvider::transitProfile, true));
    profiles.setActive(RouteProvider::transitProfile);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QCOMPARE(planner->profile(), RouteProvider::transitProfile);
    QVERIFY(planner->publicTransport());
    QVERIFY(!planner->followingTrack());
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    QVERIFY(planner->transitLegs().isEmpty());

    auto *confirm = sceneItem(window->contentItem(), QStringLiteral("navigationPointConfirm"));
    QVERIFY(confirm);
    const QList<QPair<QString, bool>> actions{
        {QStringLiteral("navDirectionsFrom"), true},
        {QStringLiteral("nav.directions"), true},
        {QStringLiteral("navReplaceDestination"), true},
        {QStringLiteral("nav.destination.replace"), true},
        {QStringLiteral("navAddDestination"), false},
        {QStringLiteral("nav.destination.add"), false},
        {QStringLiteral("navAddFirstIntermediate"), false},
        {QStringLiteral("nav.intermediate.add"), false},
    };
    for (const auto &[action, enabled] : actions) {
        QVERIFY2(window->setProperty("navigationPointAction", action),
                 qPrintable(QStringLiteral("could not set navigationPointAction to %1").arg(action)));
        QTRY_VERIFY2(confirm->isVisible(), qPrintable(QStringLiteral("%1 did not show confirmation").arg(action)));
        QCOMPARE(confirm->window(), window);
        QTRY_VERIFY2(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(confirm)), qPrintable(action));
        QTRY_VERIFY2(confirm->isEnabled() == enabled,
                     qPrintable(QStringLiteral("%1 had unexpected confirmation enabled state").arg(action)));

        QVERIFY(window->setProperty("navigationPointAction", QString()));
        QTRY_VERIFY2(!confirm->isVisible(), qPrintable(QStringLiteral("%1 left stale confirmation state").arg(action)));
    }
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    QVERIFY(planner->transitLegs().isEmpty());
}
