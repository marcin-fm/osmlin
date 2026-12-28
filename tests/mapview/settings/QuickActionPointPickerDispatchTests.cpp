#include "MapActionTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapView.h"
#include "routing/RoutePlanner.h"

#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QQmlContext>
#include <QMetaMethod>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapActionTest::quickActionWorkflowDispatchContract()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setNavigationQuickActionManual(QStringLiteral("nav.intermediate.add"), false);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *picker = window->findChild<QObject *>(QStringLiteral("quickActionPointPicker"));
    QVERIFY(map && picker);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QSignalSpy selected(picker, SIGNAL(selected(QString,int)));
    QVERIFY(selected.isValid());
    const auto run = [&](const QString &expression) {
        QQmlExpression call(engine.rootContext(), window, expression);
        call.evaluate();
        if (call.hasError())
            qWarning() << call.error();
        return !call.hasError();
    };

    // The canonical preference is automatic, but the alias has its own manual preference.
    QVERIFY(run(QStringLiteral("runQuickAction('navAddFirstIntermediate', false, undefined)")));
    QCOMPARE(window->property("navigationPointAction").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(selected.isEmpty());
    QVERIFY(window->setProperty("navigationPointAction", QString()));

    // An explicit false overrides that preference and executes the original alias.
    QVERIFY(run(QStringLiteral("runQuickAction('navAddFirstIntermediate', false, false)")));
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QCOMPARE(selected.size(), 1);
    QCOMPARE(selected.at(0).at(0).toString(), QStringLiteral("navAddFirstIntermediate"));
    QCOMPARE(selected.at(0).at(1).toInt(), 3);
    QTRY_VERIFY(map->routePlanner()->hasDestination());
    QCOMPARE(map->routePlanner()->accessibilityDestination(),
             QGeoCoordinate(map->center().y(), map->center().x()));
}

void MapActionTest::quickActionWorkflowRouteAndControlDispatch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *route = window->findChild<QObject *>(QStringLiteral("routeAction"));
    auto *picker = window->findChild<QObject *>(QStringLiteral("quickActionPointPicker"));
    QVERIFY(map && route && picker);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QSignalSpy routeTriggered(route, SIGNAL(triggered()));
    QSignalSpy selected(picker, SIGNAL(selected(QString,int)));
    QVERIFY(routeTriggered.isValid() && selected.isValid());

    const float previousZoom = map->zoom();
    QQmlExpression controlCall(engine.rootContext(), window,
                               QStringLiteral("runQuickAction('zoomIn')"));
    controlCall.evaluate();
    QVERIFY2(!controlCall.hasError(), qPrintable(controlCall.error().toString()));
    QTRY_VERIFY(map->zoom() > previousZoom);
    QVERIFY(routeTriggered.isEmpty());
    QVERIFY(selected.isEmpty());

    // A route alias is consumed by RouteQuickActions, not the point picker.
    QQmlExpression routeCall(engine.rootContext(), window,
                             QStringLiteral("runQuickAction('navigationStartStop')"));
    routeCall.evaluate();
    QVERIFY2(!routeCall.hasError(), qPrintable(routeCall.error().toString()));
    QCOMPARE(routeTriggered.size(), 1);
    QVERIFY(selected.isEmpty());
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QCOMPARE(map->routePlanner()->state(), RoutePlanner::PickStart);
}

void MapActionTest::quickActionPointPickerDispatchContract()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *picker = window->findChild<QObject *>(QStringLiteral("quickActionPointPicker"));
    QVERIFY(picker);

    const auto dispatch = [picker](const QString &canonical, const QString &original) {
        QVariant accepted;
        const bool invoked = QMetaObject::invokeMethod(
            picker, "dispatchQuickAction", Q_RETURN_ARG(QVariant, accepted),
            Q_ARG(QVariant, canonical), Q_ARG(QVariant, original), Q_ARG(QVariant, true));
        return qMakePair(invoked, accepted.toBool());
    };

    QCOMPARE(dispatch(QStringLiteral("nav.intermediate.add"),
                      QStringLiteral("navAddFirstIntermediate")), qMakePair(true, true));
    QCOMPARE(window->property("navigationPointAction").toString(),
             QStringLiteral("navAddFirstIntermediate"));
    QCOMPARE(picker->property("action").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(window->setProperty("navigationPointAction", QStringLiteral("navReplaceDestination")));
    QCOMPARE(picker->property("action").toString(), QStringLiteral("navReplaceDestination"));
    QVERIFY(window->setProperty("navigationPointAction", QString()));

    QCOMPARE(dispatch(QStringLiteral("nav.unknown"), QStringLiteral("navUnknown")),
             qMakePair(true, false));
    QCOMPARE(picker->property("action").toString(), QString());
    for (const auto &id : {QStringLiteral("add.favorite"), QStringLiteral("add.marker"),
                           QStringLiteral("gpx.add")})
        QCOMPARE(dispatch(id, id), qMakePair(true, false));
    QCOMPARE(dispatch(QStringLiteral("add.favorite"), QStringLiteral("add.marker")),
             qMakePair(true, false));

    const QVariant availableService = QVariant::fromValue(static_cast<QObject *>(&profiles));
    for (const auto &service : {QStringLiteral("favorites"), QStringLiteral("markers"),
                                QStringLiteral("tracks")}) {
        QVERIFY(picker->setProperty(service.toLatin1(), availableService));
        const auto id = service == QStringLiteral("favorites") ? QStringLiteral("add.favorite")
                       : service == QStringLiteral("markers") ? QStringLiteral("add.marker")
                                                              : QStringLiteral("gpx.add");
        QCOMPARE(dispatch(id, id), qMakePair(true, true));
        QCOMPARE(picker->property("action").toString(), id);
        QVERIFY(picker->setProperty(service.toLatin1(), QVariant()));
    }
}

void PointClearObserver::actionChanged()
{
    if (!window->property("navigationPointAction").toString().isEmpty())
        return;
    map->showPlace(target);
    reached = QTest::qWaitFor([this] { return (map->center() - target).manhattanLength() < 0.00001; });
}

void MapActionTest::programmaticPointSelectionReadsCenterAfterClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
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
    PointClearObserver observer;
    observer.window = window;
    observer.map = map;
    observer.target = QPointF(0.03, 0.01);
    const QPointF initialCenter = map->center();
    QVERIFY(qAbs(initialCenter.x() - observer.target.x()) >= 0.00001
            || qAbs(initialCenter.y() - observer.target.y()) >= 0.00001);
    QVERIFY(window->setProperty("navigationPointAction", QStringLiteral("navAddFirstIntermediate")));
    const int signalIndex = window->metaObject()->indexOfSignal("navigationPointActionChanged()");
    QVERIFY(signalIndex >= 0);
    const int slotIndex = observer.metaObject()->indexOfSlot("actionChanged()");
    QVERIFY(slotIndex >= 0);
    QVERIFY(QObject::connect(window, window->metaObject()->method(signalIndex),
                             &observer, observer.metaObject()->method(slotIndex)));
    QVERIFY(QMetaObject::invokeMethod(window, "applyNavigationPoint"));
    QVERIFY(observer.reached);
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QTRY_VERIFY(map->routePlanner()->hasDestination());
    const auto destination = map->routePlanner()->accessibilityDestination();
    QVERIFY(qAbs(destination.latitude() - 0.01) < 0.00001);
    QVERIFY(qAbs(destination.longitude() - 0.03) < 0.00001);
}
