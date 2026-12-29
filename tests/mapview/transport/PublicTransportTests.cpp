#include <OsmAndCore/QtExtensions.h>

#include "PublicTransportTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/transit/TransitStopLookup.h"
#include "routing/RouteProvider.h"
#include "settings/ApplicationProfiles.h"

#include <QDir>
#include <QtMath>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QPromise>
#include <QSemaphore>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <thread>

#include <OsmAndCore/ObfsCollection.h>

using namespace MapViewTestSupport;

void PublicTransportTest::transitStopLookupPublishesNewestOnly()
{
    MapView map;
    QPromise<TransportStops::Stop> oldRequest;
    QPromise<TransportStops::Stop> newRequest;
    oldRequest.start();
    newRequest.start();
    const auto finishRequests = qScopeGuard([&] {
        if (!oldRequest.future().isFinished())
            oldRequest.finish();
        if (!newRequest.future().isFinished())
            newRequest.finish();
    });
    map.m_transitStopLookup->m_startLookup = [&](const auto &, quint64 id, const auto &, const auto &) {
        return id == 1 ? oldRequest.future() : newRequest.future();
    };
    QSignalSpy loaded(&map, &MapView::transitStopLoaded);
    map.lookupTransitStop({}, QStringLiteral("1"));
    map.lookupTransitStop({}, QStringLiteral("2"));
    newRequest.addResult({QStringLiteral("newest"), {}});
    newRequest.finish();
    QTRY_COMPARE(loaded.size(), 1);
    QCOMPARE(loaded.first().at(0).toString(), QStringLiteral("newest"));
    TransportStops::Line transportLine;
    transportLine.reference = QStringLiteral("M42");
    transportLine.type = QStringLiteral("bus");
    transportLine.colorAttribute = QStringLiteral("#123456");
    transportLine.paths = {{{1, 2}, {3, 4}}};
    transportLine.estimated = true;
    transportLine.stopLocations = {{1, 2}, {3, 4}};
    transportLine.stopNames = {QStringLiteral("First"), QStringLiteral("Last")};
    map.m_transitStopLookup->m_stop.lines = {transportLine};
    const auto adapted = map.m_transitStopLookup->line(0);
    QVERIFY(adapted);
    QCOMPARE(adapted->line, QStringLiteral("M42"));
    QCOMPARE(adapted->type, QStringLiteral("bus"));
    QCOMPARE(adapted->colorAttribute, QStringLiteral("#123456"));
    QCOMPARE(adapted->paths, transportLine.paths);
    QCOMPARE(adapted->estimated, true);
    QCOMPARE(adapted->stopLocations, transportLine.stopLocations);
    QCOMPARE(adapted->stopNames, transportLine.stopNames);
    QCOMPARE(adapted->stops, 0);
    QVERIFY(!map.m_transitStopLookup->line(-1));
    QVERIFY(!map.m_transitStopLookup->line(1));
    oldRequest.addResult({QStringLiteral("stale"), {}});
    oldRequest.finish();
    QTRY_VERIFY(map.m_transitStopLookup->m_workers.isEmpty());
    QCOMPARE(loaded.size(), 1);
}

void PublicTransportTest::transitStopLookupInvalidatesOnMapReplacement()
{
    MapView map;
    const auto original = std::make_shared<OsmAnd::ObfsCollection>();
    const auto replacement = std::make_shared<OsmAnd::ObfsCollection>();
    map.reportMap(QStringLiteral("original"), {}, {}, original);
    QPromise<TransportStops::Stop> oldRequest;
    QPromise<TransportStops::Stop> pendingRequest;
    QPromise<TransportStops::Stop> replacementRequest;
    oldRequest.start();
    pendingRequest.start();
    replacementRequest.start();
    const auto finishRequests = qScopeGuard([&] {
        if (!oldRequest.future().isFinished())
            oldRequest.finish();
        if (!pendingRequest.future().isFinished())
            pendingRequest.finish();
        if (!replacementRequest.future().isFinished())
            replacementRequest.finish();
    });
    std::shared_ptr<const OsmAnd::IObfsCollection> seen;
    map.m_transitStopLookup->m_startLookup = [&](const auto &collection, quint64 id, const auto &, const auto &) {
        seen = collection;
        if (id == 1)
            return oldRequest.future();
        return id == 2 ? pendingRequest.future() : replacementRequest.future();
    };
    QSignalSpy loaded(&map, &MapView::transitStopLoaded);
    map.lookupTransitStop({}, QStringLiteral("1"));
    QCOMPARE(seen.get(), original.get());
    map.requestMaps({}, 0);
    oldRequest.addResult({QStringLiteral("old map"), {}});
    oldRequest.finish();
    QTRY_VERIFY(map.m_transitStopLookup->m_workers.isEmpty());
    QCOMPARE(loaded.size(), 0);
    map.lookupTransitStop({}, QStringLiteral("2"));
    map.requestMaps({}, 0);
    map.reportMap(QStringLiteral("replacement"), {}, {}, replacement);
    pendingRequest.addResult({QStringLiteral("replaced map"), {}});
    pendingRequest.finish();
    QTRY_VERIFY(map.m_transitStopLookup->m_workers.isEmpty());
    QCOMPARE(loaded.size(), 0);
    map.lookupTransitStop({}, QStringLiteral("3"));
    QCOMPARE(seen.get(), replacement.get());
    replacementRequest.addResult({QStringLiteral("new map"), {}});
    replacementRequest.finish();
    QTRY_COMPARE(loaded.size(), 1);
    QCOMPARE(loaded.first().at(0).toString(), QStringLiteral("new map"));
}

void PublicTransportTest::transitStopLookupWaitsDuringMapDestruction()
{
    auto *map = new MapView;
    QPromise<TransportStops::Stop> request;
    request.start();
    map->m_transitStopLookup->m_startLookup = [&](const auto &, quint64, const auto &, const auto &) {
        return request.future();
    };
    map->lookupTransitStop({}, QStringLiteral("1"));
    QSemaphore destructionReturned;
    bool returnedBeforeCompletion = false;
    std::thread finish([&] {
        returnedBeforeCompletion = destructionReturned.tryAcquire(1, 300);
        request.addResult({QStringLiteral("finished"), {}});
        request.finish();
    });
    delete map;
    destructionReturned.release();
    finish.join();
    QVERIFY(!returnedBeforeCompletion);
}

static void scrollToLastExclusion(QQuickWindow *window, QPointingDevice *touch, QQuickItem *list)
{
    auto *lastOption = sceneItem(window->contentItem(), QStringLiteral("avoid_subway"));
    QVERIFY(lastOption);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    saveScreenshot(window, QStringLiteral("phone-avoid-transport-types-top.png"));
    const auto swipe = [window, touch, list] {
        const auto start = list->mapToScene({list->width() * 0.6, list->height() * 0.85}).toPoint();
        const auto end = list->mapToScene({list->width() * 0.6, list->height() * 0.15}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    };
    for (int attempt = 0; attempt < 3 && !list->property("atYEnd").toBool(); ++attempt)
        swipe();
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QTRY_VERIFY(list->contains(list->mapFromScene(sceneCenter(lastOption))));
    saveScreenshot(window, QStringLiteral("phone-avoid-transport-types-bottom.png"));
}

template<typename Lookup, typename Tap>
static void openTransportExclusions(QQuickWindow *window, MapView *map, QQuickItem *&list,
                                    const Lookup &item, const Tap &tap)
{
    QVERIFY(tap("routeOptions"));
    QTRY_VERIFY(item("routeSheetAvoidTransportTypes") && item("routeSheetAvoidTransportTypes")->isVisible());
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-transit-settings.png"));
    QVERIFY(tap("routeSheetAvoidTransportTypes"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("avoidTransportTypesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("avoid_bus") && item("avoid_bus")->isVisible());
    QTRY_VERIFY(item("avoid_subway") && item("avoid_subway")->isVisible());
    QQuickItem *scrollView = item("avoidTransportTypesList");
    QVERIFY(scrollView);
    list = scrollView->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(!list->property("moving").toBool());
    QTRY_VERIFY(item("avoid_bus") && list->contains(list->mapFromScene(sceneCenter(item("avoid_bus")))));
    QVERIFY(!map->isEnabled());
    QVERIFY(layersReady(window));
}

void PublicTransportTest::editsTransportExclusionsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 320}, {QStringLiteral("height"), 360}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::transitProfile);
    planner->begin();

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    const QString key = QStringLiteral("routing/switches/public_transport/avoid_bus");
    QQuickItem *list = nullptr;
    const auto excludeBuses = [&] {
        auto *row = item("avoid_bus");
        QVERIFY(row && row->isVisible() && row->isEnabled());
        QVERIFY(!row->property("checked").toBool());
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        QVERIFY(indicator && indicator->isVisible());
        QVERIFY(!window->grabWindow().isNull());
        const auto point = sceneCenter(indicator);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QSignalSpy toggled(row, SIGNAL(toggled()));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_COMPARE(toggled.count(), 1);
        QVERIFY(row->property("checked").toBool());
    };

    openTransportExclusions(window, map, list, item, tap);
    if (QTest::currentTestFailed())
        return;
    scrollToLastExclusion(window, touch, list);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap("cancelAvoidTransportTypes"));
    QTRY_VERIFY(map->isEnabled());

    openTransportExclusions(window, map, list, item, tap);
    if (QTest::currentTestFailed())
        return;
    excludeBuses();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!settings.contains(key));
    QVERIFY(tap("cancelAvoidTransportTypes"));
    QTRY_VERIFY(!item("avoid_bus") || !item("avoid_bus")->isVisible());
    QVERIFY(!settings.contains(key));

    openTransportExclusions(window, map, list, item, tap);
    if (QTest::currentTestFailed())
        return;
    excludeBuses();
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-avoid-transport-types.png"));
    QVERIFY(tap("applyAvoidTransportTypes"));
    QTRY_VERIFY(settings.value(key).toBool());
}

namespace {
template<typename Lookup, typename Tap>
void exerciseStopLayer(QQuickWindow *window, MapView *map, QPointingDevice *touch,
                       QSignalSpy &selected, const Lookup &item, const Tap &tap)
{
    auto *list = item(QStringLiteral("mapConfigurationList"));
    QVERIFY(list);
    const auto stopControl = [&] { return item(QStringLiteral("transportStops")); };
    QTRY_VERIFY(stopControl() && stopControl()->isVisible());
    const auto listPoint = list->mapFromScene(sceneCenter(stopControl()));
    if (listPoint.y() > list->height() - 40)
        list->setProperty("contentY", list->property("contentY").toReal() + listPoint.y() - list->height() / 2);
    QTRY_VERIFY(stopControl() && list->contains(list->mapFromScene(sceneCenter(stopControl()))));
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(stopControl()));
    QTRY_VERIFY(map->renderOptions().contains(QStringLiteral("transportStops")));
    const auto master = [&] { return item(QStringLiteral("showTransport")); };
    const auto checkMaster = [&](bool expected) {
        QTRY_VERIFY(master() && master()->isVisible());
        const auto masterPoint = list->mapFromScene(sceneCenter(master()));
        if (!list->contains(masterPoint))
            list->setProperty("contentY", list->property("contentY").toReal() + masterPoint.y() - list->height() / 2);
        QTRY_VERIFY(list->contains(list->mapFromScene(sceneCenter(master()))));
        QVERIFY(master()->property("checked").isValid());
        QCOMPARE(master()->property("checked").toBool(), expected);
    };
    checkMaster(true);
    if (QTest::currentTestFailed()) return;
    // The master indicator hides the layer without forgetting selected types.
    const auto toggleIndicator = [&] {
        auto *indicator = master()->property("indicator").template value<QQuickItem *>();
        QVERIFY(indicator && indicator->isVisible());
        const auto point = sceneCenter(indicator);
        QVERIFY(list->contains(list->mapFromScene(point)));
        QVERIFY(master()->contains(master()->mapFromScene(point)));
        QSignalSpy changed(map, &MapView::showTransportChanged);
        QTest::touchEvent(window, touch).press(0, point, window);
        const bool pressed = QTest::qWaitFor([&] {
            return master() && master()->property("pressed").toBool();
        });
        QTest::touchEvent(window, touch).release(0, point, window);
        QVERIFY(pressed);
        QTRY_COMPARE(changed.count(), 1);
        QTRY_COMPARE(master()->property("checked").toBool(), map->showTransport());
        QVERIFY(map->renderOptions().contains(QStringLiteral("transportStops")));
    };
    toggleIndicator();
    if (QTest::currentTestFailed()) return;
    QVERIFY(!map->showTransport());
    toggleIndicator();
    if (QTest::currentTestFailed()) return;
    QVERIFY(map->showTransport());
    tap(sceneCenter(master()));
    QTRY_VERIFY(!map->showTransport());
    QTRY_VERIFY(!master()->property("checked").toBool());
    QVERIFY(map->renderOptions().contains(QStringLiteral("transportStops")));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeConfigureMap")), "trigger"));
    QVERIFY(layersReady(window));
    QTest::qWait(1000);
    tap(sceneCenter(map));
    QTest::qWait(500);
    QCOMPARE(selected.size(), 0);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    QVERIFY(layersReady(window));
    list = item(QStringLiteral("mapConfigurationList"));
    QVERIFY(list);
    checkMaster(false);
    if (QTest::currentTestFailed()) return;
    tap(sceneCenter(master()));
    QTRY_VERIFY(map->showTransport());
    QTRY_VERIFY(master()->property("checked").toBool());
    QVERIFY(map->renderOptions().contains(QStringLiteral("transportStops")));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeConfigureMap")), "trigger"));
    QVERIFY(layersReady(window));
}

void locateStationLine(QQuickWindow *window, QQuickItem *linesView, int count, int index, QPoint &lineCenter)
{
    QVERIFY(linesView);
    QTRY_COMPARE(linesView->property("count").toInt(), count);
    QVERIFY(QMetaObject::invokeMethod(linesView, "forceLayout"));
    QVERIFY(QMetaObject::invokeMethod(linesView, "positionViewAtIndex",
                                      Q_ARG(int, index), Q_ARG(int, 2)));
    QVERIFY(QMetaObject::invokeMethod(linesView, "forceLayout"));
    QQuickItem *lineItem = nullptr;
    const auto findLine = [&] {
        lineItem = nullptr;
        return QMetaObject::invokeMethod(linesView, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, lineItem),
                                         Q_ARG(int, index))
            && lineItem && lineItem->objectName() == QStringLiteral("transportLine-63")
            && lineItem->isVisible();
    };
    QTRY_VERIFY(findLine());
    lineCenter = sceneCenter(lineItem);
    QVERIFY(QRect(QPoint(), window->size()).contains(lineCenter));
    QVERIFY(linesView->contains(linesView->mapFromScene(lineCenter)));
}
}

void PublicTransportTest::browsesTransitStopWithTouch()
{
    const auto file = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_archive.obf")));
    const auto route = RouteProvider::calculate({file}, {35.3072, 45.7406}, {35.3248, 45.7479},
                                                RouteProvider::transitProfile);
    QVERIFY2(!route.transit.isEmpty(), qPrintable(route.error));
    const auto boarding = route.transit.first().legs.at(1).start;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({file}, boarding, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{file});
    QTRY_VERIFY(QLineF(map->center(), boarding).length() < 0.00005);

    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QSignalSpy selected(map, &MapView::transitStopSelected);
    tap(sceneCenter(map));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    QCOMPARE(selected.size(), 0);
    exerciseStopLayer(window, map, touch, selected, item, tap);
    if (QTest::currentTestFailed())
        return;

    QSignalSpy loaded(map, &MapView::transitStopLoaded);
    // A second touch within the double-tap interval cancels the pending pick.
    tap(sceneCenter(map));
    QTRY_VERIFY_WITH_TIMEOUT(!selected.isEmpty(), 6000);
    QTRY_COMPARE(loaded.size(), 1);
    const auto stop = loaded.first();
    QCOMPARE(stop.at(0).toString(), QStringLiteral("S-Bahnhof Strehlen"));
    const auto lines = stop.at(1).toList();
    const auto line = std::find_if(lines.cbegin(), lines.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("reference")).toString() == QStringLiteral("63");
    });
    QVERIFY(line != lines.cend());
    QVERIFY(!line->toMap().value(QStringLiteral("nearby")).toBool());
    QVERIFY(line->toMap().contains(QStringLiteral("estimated")));
    const auto stops = line->toMap().value(QStringLiteral("stops")).toList();
    QVERIFY(stops.size() >= 3);
    QVERIFY(std::any_of(stops.cbegin(), stops.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("S-Bahnhof Strehlen");
    }));
    QVERIFY(layersReady(window));
    auto *page = item(QStringLiteral("transportStopPage"));
    QVERIFY(page);
    QTRY_VERIFY(!page->property("loading").toBool());
    QCOMPARE(page->property("selectedLine").toInt(), -1);
    QPoint lineCenter;
    locateStationLine(window, item(QStringLiteral("transportStopLines")), int(lines.size()),
                      int(std::distance(lines.cbegin(), line)), lineCenter);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-transport-stop.png"));
    tap(lineCenter);
    QTRY_VERIFY(item(QStringLiteral("transportLineStop-0")) && item(QStringLiteral("transportLineStop-0"))->isVisible());
    QTRY_VERIFY(item(QStringLiteral("transportLineGeometryWarning")));
    QCOMPARE(item(QStringLiteral("transportLineGeometryWarning"))->isVisible(),
             line->toMap().value(QStringLiteral("estimated")).toBool());
    saveScreenshot(window, QStringLiteral("phone-transport-line.png"));
    const int initialStop = page->property("selectedStop").toInt();
    QVERIFY(initialStop >= 0);
    auto *previous = item(QStringLiteral("previousTransportStop"));
    auto *next = item(QStringLiteral("nextTransportStop"));
    QVERIFY(previous);
    QVERIFY(next);
    QCOMPARE(previous->isEnabled(), initialStop > 0);
    QCOMPARE(next->isEnabled(), initialStop + 1 < stops.size());
    const int delta = initialStop + 1 < stops.size() ? 1 : -1;
    tap(sceneCenter(delta > 0 ? next : previous));
    QTRY_COMPARE(page->property("selectedStop").toInt(), initialStop + delta);
    const auto selectedLocation = stops.at(initialStop + delta).toMap()
                                      .value(QStringLiteral("location")).toPointF();
    QTRY_VERIFY(QLineF(map->center(), selectedLocation).length() < 0.00005);
    QVERIFY(map->transitLineVisible());
    tap(sceneCenter(delta > 0 ? previous : next));
    QTRY_COMPARE(page->property("selectedStop").toInt(), initialStop);
    QTRY_VERIFY(QLineF(map->center(), stops.at(initialStop).toMap()
                                      .value(QStringLiteral("location")).toPointF()).length() < 0.00005);
    auto *show = window->findChild<QObject *>(QStringLiteral("showTransportLine"));
    QVERIFY(show);
    QVERIFY(QMetaObject::invokeMethod(show, "trigger"));
    QTRY_VERIFY(!item(QStringLiteral("transportStopPage")));
    QTRY_VERIFY(QLineF(map->center(), stops.at(initialStop).toMap()
                                      .value(QStringLiteral("location")).toPointF()).length() < 0.00005);
    QTRY_VERIFY(map->transitLineVisible());
    QTRY_VERIFY(showsRoute(mapImage(window)));
    saveScreenshot(window, QStringLiteral("phone-transport-line-map.png"));
    // A station line belongs to the stop, not the planner's itinerary.
    QSignalSpy routeChanges(map->routePlanner(), &RoutePlanner::routeChanged);
    QSignalSpy visibility(map, &MapView::transitLineVisibleChanged);
    map->routePlanner()->clear();
    QCOMPARE(routeChanges.count(), 1);
    QVERIFY(map->transitLineVisible());
    QCOMPARE(visibility.count(), 0);
    QTRY_VERIFY(item(QStringLiteral("clearTransitLine")) && item(QStringLiteral("clearTransitLine"))->isVisible());
    tap(sceneCenter(item(QStringLiteral("clearTransitLine"))));
    QTRY_VERIFY(!map->transitLineVisible());
    QCOMPARE(visibility.count(), 1);
    QTRY_VERIFY(!showsTrack(window->grabWindow(), qRgb(78, 78, 255)));

    map->lookupTransitStop({24.1, 56.95}, QStringLiteral("0"));
    QTRY_COMPARE(loaded.size(), 2);
    QVERIFY(loaded.last().at(1).toList().isEmpty());
}

static void compareTransitWorker(const QUrl &file, QPointF start, QPointF end, const RouteProvider::Route &plan)
{
    RouteProvider::Options options;
    options.progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto result = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, options);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QCOMPARE(result.transit.size(), plan.transit.size());
    for (qsizetype i = 0; i < plan.transit.size(); ++i) {
        const auto &trip = result.transit.at(i);
        const auto &expected = plan.transit.at(i);
        QCOMPARE(trip.duration, expected.duration);
        QCOMPARE(trip.walkingDistance, expected.walkingDistance);
        QCOMPARE(trip.transfers, expected.transfers);
        QCOMPARE(trip.legs.size(), expected.legs.size());
        for (qsizetype j = 0; j < trip.legs.size(); ++j) {
            const auto &a = trip.legs.at(j);
            const auto &b = expected.legs.at(j);
            QCOMPARE(a.start, b.start);
            QCOMPARE(a.end, b.end);
            QCOMPARE(a.from, b.from);
            QCOMPARE(a.to, b.to);
            QCOMPARE(a.type, b.type);
            QCOMPARE(a.line, b.line);
            QCOMPARE(a.stops, b.stops);
            QCOMPARE(a.distance, b.distance);
            QCOMPARE(a.duration, b.duration);
            QCOMPARE(a.paths, b.paths);
            QCOMPARE(a.estimated, b.estimated);
            QCOMPARE(a.colorAttribute, b.colorAttribute);
            QCOMPARE(a.stopLocations, b.stopLocations);
            QCOMPARE(a.interval, b.interval);
            QCOMPARE(a.transferTime, b.transferTime);
            QCOMPARE(a.stopNames, b.stopNames);
        }
    }
}

namespace {
struct TransitJourney
{
    const QUrl file = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_archive.obf")));
    const QPointF start{35.3072, 45.7406};
    const QPointF end{35.3248, 45.7479};
};
}

void PublicTransportTest::routesPublicTransportOffline()
{
    const auto [file, start, end] = TransitJourney{};
    const auto plan = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile);
    QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
    compareTransitWorker(file, start, end, plan);
    if (QTest::currentTestFailed())
        return;
    RoutePlanner planner;
    planner.setMaps({file});
    planner.setProfile(RouteProvider::transitProfile);
    planner.beginFrom(start);
    planner.choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QCOMPARE(plan.transit.size(), 1);
    const auto choices = planner.transitChoices();
    QCOMPARE(choices.size(), plan.transit.size());
    const auto choice = choices.first().toMap();
    const auto &itinerary = plan.transit.first();
    QVERIFY(qAbs(choice.value(QStringLiteral("duration")).toDouble() - itinerary.duration) < 0.01);
    QVERIFY(qAbs(choice.value(QStringLiteral("walkingDistance")).toDouble() - itinerary.walkingDistance) < 0.01);
    const QPointF intermediate(35.315, 45.744);
    QVERIFY(planner.quickActionPoint(intermediate, 3));
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner.stops(), QList<QPointF>{intermediate});
    QVERIFY(planner.quickActionRemoveNext());
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(plan.points.isEmpty());
    QCOMPARE(itinerary.transfers, 0);
    QVERIFY(itinerary.duration > 0);
    QVERIFY(itinerary.walkingDistance > 0);
    QCOMPARE(itinerary.legs.size(), 3);
    QCOMPARE(itinerary.legs.first().start, start);
    QVERIFY(itinerary.legs.first().walking());
    const auto &ride = itinerary.legs.at(1);
    QCOMPARE(ride.type, QStringLiteral("bus"));
    QCOMPARE(ride.line, QStringLiteral("63"));
    QCOMPARE(ride.colorAttribute, QStringLiteral("subwayTextBlueColor"));
    QCOMPARE(ride.from, QStringLiteral("S-Bahnhof Strehlen"));
    QCOMPARE(ride.to, QStringLiteral("Karcherallee"));
    QCOMPARE(ride.stops, 2);
    QCOMPARE(ride.transferTime, 0);
    QCOMPARE(ride.stopLocations.size(), 3);
    QCOMPARE(ride.stopNames.size(), 3);
    QCOMPARE(ride.stopNames.first(), ride.from);
    QCOMPARE(ride.stopNames.last(), ride.to);
    QCOMPARE(ride.stopLocations.first(), ride.start);
    QCOMPARE(ride.stopLocations.last(), ride.end);
    QVERIFY(ride.stopLocations.at(1) != ride.start);
    QVERIFY(ride.stopLocations.at(1) != ride.end);
    QCOMPARE(itinerary.legs.first().end, ride.start);
    QVERIFY(ride.distance > 0);
    QVERIFY(ride.duration > 0);
    QVERIFY(!ride.paths.isEmpty());
    QVERIFY(ride.paths.first().size() > 2);
    QVERIFY(!ride.estimated);
    QVERIFY(itinerary.legs.last().walking());
    QCOMPARE(itinerary.legs.last().start, ride.end);
    QCOMPARE(itinerary.legs.last().end, end);
    const auto &access = itinerary.legs.first();
    const auto &egress = itinerary.legs.last();
    QVERIFY(!access.estimated || !egress.estimated);
    for (const auto *walk : {&access, &egress}) {
        QCOMPARE(walk->paths.size(), 1);
        const auto &path = walk->paths.first();
        QVERIFY(path.size() >= 2);
        if (walk->estimated)
            QCOMPARE(path, (QList<QPointF>{walk->start, walk->end}));
        else
            QVERIFY((path != QList<QPointF>{walk->start, walk->end}));
    }
    QVERIFY(qAbs(itinerary.walkingDistance - access.distance - egress.distance) < 0.01);
    QVERIFY(qAbs(itinerary.duration - access.duration - ride.duration - egress.duration) < 0.01);
}

void PublicTransportTest::rejectsMissingTransitCoverage()
{
    const auto [file, start, end] = TransitJourney{};
    const auto noMaps = RouteProvider::calculate({}, start, end, RouteProvider::transitProfile);
    QVERIFY(!noMaps.error.isEmpty());
    QVERIFY(noMaps.transit.isEmpty());
    const auto noCoverage = RouteProvider::calculate({file}, {24.10, 56.95}, {24.20, 56.95},
                                                     RouteProvider::transitProfile);
    QVERIFY(!noCoverage.error.isEmpty());
    QVERIFY(noCoverage.transit.isEmpty());
}

void PublicTransportTest::restrictsTransitAlternatives()
{
    const auto [file, start, end] = TransitJourney{};
    RouteProvider::Options noBuses;
    noBuses.switches.insert(QStringLiteral("avoid_bus"), true);
    const auto withoutBus = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, noBuses);
    for (const auto &alternative : withoutBus.transit) {
        for (const auto &leg : alternative.legs)
            QVERIFY(leg.type != QLatin1String("bus"));
    }
    RouteProvider::Options noTransfers;
    noTransfers.numericChoices.insert(QStringLiteral("max_num_changes"), QStringLiteral("0.0"));
    const auto direct = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, noTransfers);
    QVERIFY2(!direct.transit.isEmpty(), qPrintable(direct.error));
    for (const auto &alternative : direct.transit)
        QCOMPARE(alternative.transfers, 0);
}

void PublicTransportTest::rejectsIntermediateTransitDestination()
{
    const auto [file, start, end] = TransitJourney{};
    const QPointF intermediate(35.315, 45.744);
    const auto withStop = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile,
                                                   {intermediate});
    QCOMPARE(withStop.error, QCoreApplication::translate(
                                "RouteProvider", "Public transport does not support intermediate destinations."));
    QVERIFY(withStop.transit.isEmpty());
    QVERIFY(withStop.points.isEmpty());
}

namespace {
bool itineraryFitsCamera(MapView *map, const QList<QPointF> &geometry)
{
    // Project this local itinerary into logical Web Mercator pixels at the
    // reported zoom. This checks camera fit, not occlusion by UI overlays.
    const auto project = [](QPointF point) {
        return QPointF(point.x() / 360.0,
                       std::asinh(std::tan(qDegreesToRadians(point.y()))) / (2 * M_PI));
    };
    const auto center = project(map->center());
    const double worldPixels = 256.0 * std::exp2(map->zoom());
    const double radius = std::min(map->width(), map->height()) / 2;
    return std::all_of(geometry.cbegin(), geometry.cend(), [&](QPointF point) {
        return QLineF(center, project(point)).length() * worldPixels < radius;
    });
}
}

void PublicTransportTest::showsTransitItineraryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("public_transport"), true));
    const auto file = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_archive.obf")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{file}},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{file});
    auto *planner = map->routePlanner();
    planner->beginFrom({35.3072, 45.7406});

    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QString &name) {
        if (QTest::currentTestFailed() || !QTest::qWaitFor([&] { return item(name) && item(name)->isVisible(); }))
            return false;
        if (window->grabWindow().isNull())
            return false;
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    const auto openRouteDirections = [&] {
        if (!tap(QStringLiteral("routeDirections"))
            || !QTest::qWaitFor([&] { return item(QStringLiteral("routeDirectionsPage")); }))
            return false;
        return layersReady(window);
    };
    QVERIFY(tap(QStringLiteral("routeProfile")));
    auto *selector = item(QStringLiteral("routeProfile"));
    QVERIFY(selector);
    auto *popup = selector->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *profileChoices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(profileChoices);
    const auto transitChoice = [profileChoices] {
        return sceneItem(profileChoices, QStringLiteral("routeProfile-public_transport"));
    };
    QTRY_VERIFY(transitChoice() && transitChoice()->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QTest::touchEvent(window, touch).press(0, sceneCenter(transitChoice()), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(transitChoice()), window);
    QTRY_COMPARE(planner->profile(), RouteProvider::transitProfile);
    planner->choosePoint({35.3248, 45.7479});
    QTRY_VERIFY2(planner->state() == RoutePlanner::Ready, qPrintable(planner->error()));
    QCOMPARE(planner->transitLegs().size(), 3);
    QCOMPARE(planner->transitChoices().size(), 1);
    const auto choice = planner->transitChoices().first().toMap();
    QCOMPARE(choice.value(QStringLiteral("transfers")).toInt(), 0);
    QVERIFY(choice.value(QStringLiteral("title")).toString().contains(QStringLiteral("0 transfer")));
    QVERIFY(!planner->canSaveTrack());
    planner->startGuidance();
    QVERIFY(!planner->guiding());
    QTRY_VERIFY(item(QStringLiteral("startGuidance")) && !item(QStringLiteral("startGuidance"))->isVisible());
    QVERIFY(openRouteDirections());
    QTRY_VERIFY(item(QStringLiteral("routeDirectionRow-1")));
    QVERIFY(planner->summary().contains(QStringLiteral("0 transfer")));
    const auto rideDetails = planner->transitLegs().at(1).toMap();
    QVERIFY(rideDetails.value(QStringLiteral("description")).toString().contains(QStringLiteral("2 stop")));
    QVERIFY(!rideDetails.value(QStringLiteral("description")).toString().contains(QStringLiteral("Change:")));
    QCOMPARE(rideDetails.value(QStringLiteral("walking")).toBool(), false);
    QCOMPARE(rideDetails.value(QStringLiteral("estimated")).toBool(), false);
    QVERIFY(rideDetails.contains(QStringLiteral("interval")));
    QVERIFY(!rideDetails.value(QStringLiteral("description")).toString().contains(
        QStringLiteral("departure times unavailable"), Qt::CaseInsensitive));
    QTRY_VERIFY(item(QStringLiteral("transitScheduleNotice")) && item(QStringLiteral("transitScheduleNotice"))->isVisible());
    QCOMPARE(item(QStringLiteral("transitScheduleNotice"))->property("text").toString(),
             QStringLiteral("osmlin does not currently show scheduled departure times."));
    const auto stops = rideDetails.value(QStringLiteral("stops")).toList();
    QCOMPARE(stops.size(), 3);
    QCOMPARE(stops.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("S-Bahnhof Strehlen"));
    QCOMPARE(stops.last().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Karcherallee"));
    const auto interval = rideDetails.value(QStringLiteral("interval")).toString();
    if (interval.trimmed().isEmpty()) {
        QVERIFY(!rideDetails.value(QStringLiteral("description")).toString().contains(QStringLiteral("Interval:")));
        QVERIFY(!choice.value(QStringLiteral("title")).toString().contains(QStringLiteral("Interval:")));
    } else {
        QVERIFY(rideDetails.value(QStringLiteral("description")).toString().contains(interval));
        QVERIFY(choice.value(QStringLiteral("title")).toString().contains(interval));
    }
    const auto walkDetails = planner->transitLegs().first().toMap();
    QCOMPARE(walkDetails.value(QStringLiteral("walking")).toBool(), true);
    QVERIFY(!walkDetails.value(QStringLiteral("description")).toString().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-public-transport.png"));

    QVERIFY(tap(QStringLiteral("transitBoardingStop-1")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), stops.first().toMap().value(QStringLiteral("location")).toPointF()).length() < 0.00005);
    QVERIFY(openRouteDirections());
    QVERIFY(tap(QStringLiteral("transitExpandStops-1")));
    QTRY_VERIFY(item(QStringLiteral("transitIntermediateStop-1-0")));
    QVERIFY(tap(QStringLiteral("transitIntermediateStop-1-0")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), stops.at(1).toMap().value(QStringLiteral("location")).toPointF()).length() < 0.00005);
    QVERIFY(openRouteDirections());
    QVERIFY(tap(QStringLiteral("transitAlightingStop-1")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), stops.last().toMap().value(QStringLiteral("location")).toPointF()).length() < 0.00005);
    QVERIFY(openRouteDirections());
    QVERIFY(tap(QStringLiteral("routeDirectionRow-0")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(map->transitLineVisible());
    QVERIFY(openRouteDirections());
    QTRY_VERIFY(!map->transitLineVisible());
    QCOMPARE(planner->transitIndex(), 0);
    QCOMPARE(planner->transitLegs().at(1).toMap(), rideDetails);
    QVERIFY(tap(QStringLiteral("routeDirectionTitle-1")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(map->transitLineVisible());
    map->showTransitLeg(-1);
    map->showTransitLeg(planner->transitLegs().size());
    QVERIFY(map->transitLineVisible());
    saveScreenshot(window, QStringLiteral("phone-public-transport-map.png"));
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(78, 78, 255)));

    QList<QPointF> geometry;
    for (const auto &leg : planner->m_result.m_route.transit.first().legs) {
        geometry.append(leg.stopLocations);
        for (const auto &path : leg.paths)
            geometry.append(path);
    }
    QVERIFY(!geometry.isEmpty());

    // Keep the focused ride, but make a stale camera close enough that it cannot
    // fit the itinerary even though its center passes the loose check below.
    map->showLinkedPlace({35.316, 45.744}, 18);
    QTRY_VERIFY(map->zoom() >= 17.9);
    QTRY_VERIFY(QLineF(map->center(), QPointF(35.316, 45.744)).length() < 0.00005);
    QVERIFY(!itineraryFitsCamera(map, geometry));
    QVERIFY(map->transitLineVisible());
    map->showTransitRoute();
    QTRY_VERIFY(!map->transitLineVisible());
    QTRY_VERIFY(QLineF(map->center(), QPointF(35.316, 45.744)).length() < 0.008);
    QTRY_VERIFY(itineraryFitsCamera(map, geometry));
    QVERIFY(tap(QStringLiteral("routeDirections")));
    QTRY_VERIFY(item(QStringLiteral("routeDirectionsPage")));
    QCOMPARE(planner->transitIndex(), 0);
    QCOMPARE(planner->transitLegs().at(1).toMap(), rideDetails);
    // Exercise interval-bearing and transfer alternatives even when the offline
    // fixture contains only a single direct route without an interval tag.
    auto alternative = planner->m_result.m_route.transit.first();
    alternative.legs[1].interval = QStringLiteral("00:15");
    auto secondRide = alternative.legs.at(1);
    secondRide.line = QStringLiteral("12");
    secondRide.interval = QStringLiteral("20");
    secondRide.transferTime = 180;
    // Only the second itinerary crosses this point, between stops.
    const QPointF detour(35.346, 45.744);
    QVERIFY(!secondRide.paths.isEmpty() && secondRide.paths.first().size() >= 2);
    secondRide.paths.first().insert(1, detour);
    alternative.legs.insert(2, secondRide);
    alternative.transfers = 1;
    planner->m_result.m_route.transit[0].legs[1].interval = QStringLiteral("00:15");
    emit planner->routeChanged();
    QTRY_VERIFY(item(QStringLiteral("transitSingleInterval"))
                && item(QStringLiteral("transitSingleInterval"))->isVisible());
    QVERIFY(item(QStringLiteral("transitSingleInterval"))
                ->property("text").toString().contains(QStringLiteral("00:15")));
    planner->m_result.m_route.transit.append(alternative);
    emit planner->routeChanged();
    QVERIFY(item(QStringLiteral("transitSingleInterval")));
    QTRY_VERIFY(!item(QStringLiteral("transitSingleInterval"))->isVisible());
    const auto choices = planner->transitChoices();
    QCOMPARE(choices.at(1).toMap().value(QStringLiteral("transfers")).toInt(), 1);
    QVERIFY(choices.at(1).toMap().value(QStringLiteral("title")).toString().contains(QStringLiteral("1 transfer")));
    QVERIFY(choices.at(1).toMap().value(QStringLiteral("intervals")).toString().contains(QStringLiteral("00:15")));
    QVERIFY(choices.at(1).toMap().value(QStringLiteral("intervals")).toString().contains(QStringLiteral("20")));
    planner->setTransitIndex(1);
    for (const int rideIndex : {1, 2}) {
        QVERIFY(!planner->transitLegs().at(rideIndex).toMap().value(QStringLiteral("description")).toString().contains(
            QStringLiteral("departure times unavailable"), Qt::CaseInsensitive));
    }
    QVERIFY(item(QStringLiteral("transitScheduleNotice"))->isVisible());
    QCOMPARE(planner->transitLegs().at(2).toMap().value(QStringLiteral("transferTime")).toDouble(), 180.0);
    QVERIFY(planner->transitLegs().at(2).toMap().value(QStringLiteral("description")).toString().contains(QStringLiteral("Change:")));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item(QStringLiteral("routeDirectionTitle-1")));
    QVERIFY(tap(QStringLiteral("routeDirectionTitle-1")));
    QTRY_VERIFY(!item(QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(map->transitLineVisible());
    QVERIFY(tap(QStringLiteral("routeDirections")));
    QTRY_VERIFY(item(QStringLiteral("routeDirectionsPage")));
    QCOMPARE(planner->transitIndex(), 1);
    QCOMPARE(planner->transitLegs().at(2).toMap().value(QStringLiteral("interval")).toString(), QStringLiteral("20"));
    QSignalSpy visibility(map, &MapView::transitLineVisibleChanged);
    QVERIFY(!map->transitLineVisible());
    // The original geometry is still present. A fit of only the first
    // itinerary (or only the stops) would miss the added path point.
    geometry.append(detour);
    map->showLinkedPlace({35.316, 45.744}, 18);
    QTRY_VERIFY(map->zoom() >= 17.9);
    QVERIFY(!itineraryFitsCamera(map, geometry));
    map->showTransitRoute();
    QTRY_VERIFY(itineraryFitsCamera(map, geometry));
    map->showTransitLeg(1);
    QVERIFY(map->transitLineVisible());
    QCOMPARE(visibility.count(), 1);
    map->showTransitLeg(2);
    QVERIFY(map->transitLineVisible());
    QCOMPARE(visibility.count(), 1);
    planner->clear();
    QVERIFY(!map->transitLineVisible());
    QCOMPARE(visibility.count(), 2);
    QVERIFY(planner->transitLegs().isEmpty());
    QVERIFY(!planner->transitItinerary());
    map->showTransitLeg(1);
    QVERIFY(!map->transitLineVisible());
    QCOMPARE(visibility.count(), 2);
}
