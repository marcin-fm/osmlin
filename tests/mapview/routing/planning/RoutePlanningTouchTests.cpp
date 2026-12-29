#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "settings/UnitFormatter.h"
#include "search/SearchHistory.h"
#include "search/MapSearch.h"
#include "mapview/location/TestPositionSource.h"
#include "fixtures/MapDownloadFixtures.h"
#include "tracks/Tracks.h"

#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QLineF>
#include <QFileInfo>
#include <QPointer>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QAccessible>
#include <QSignalSpy>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <utility>

using namespace MapViewTestSupport;

static void checkRoutePanelSwipes()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 800}, {QStringLiteral("height"), 400}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF center(24.159547, 56.92607);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, center, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({center, QPointF(24.169659, 56.923128)}));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("routePanel"));
    QTRY_VERIFY(panel && panel->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto swipe = [window, touch](QPoint start, int distance) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, start - QPoint(0, distance * step / 10), window);
        }
        QTest::touchEvent(window, touch).release(0, start - QPoint(0, distance), window);
    };
    const QPoint panelStart = panel->mapToScene({panel->width() * 0.5, panel->height() * 0.5}).toPoint();
    QVERIFY(panel->contains(panel->mapFromScene(panelStart)));
    const auto before = map->center();
    swipe(panelStart, 100);
    QTest::qWait(300);
    QCOMPARE(map->center(), before);
    const QPoint exposed = panel->mapToScene({panel->width() * 0.5, -20}).toPoint();
    QVERIFY(exposed.y() > 0 && !panel->contains(panel->mapFromScene(exposed)));
    swipe(exposed, 80);
    QTRY_VERIFY(map->center() != before);
}

void MapViewTest::clearsOrdinaryRoutePixels()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto stylePath = directory.filePath(QStringLiteral("route-clear.render.xml"));
    QVERIFY(MapDownloadFixtures::writeFile(stylePath, R"(<renderingStyle name="Route clear" depends="default">
      <renderingAttribute name="route"><case color="#ef12d7"/></renderingAttribute>
    </renderingStyle>)"));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto renderedFrames = std::make_shared<std::atomic_uint>(0);
    map->m_renderObserver = [renderedFrames](const auto *renderer, qreal) {
        if (renderer)
            renderedFrames->fetch_add(1, std::memory_order_relaxed);
    };
    const QPointF center(24.164603, 56.924599);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, center, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    const auto style = map->importMapStyle(QUrl::fromLocalFile(stylePath));
    QVERIFY(!style.isEmpty());
    QVERIFY(map->setMapAppearance(style, 100, 100));

    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const auto startFlag = qRgb(0x7c, 0xb3, 0x42);
    const auto destinationPost = qRgb(0x4d, 0x65, 0xf8);
    planner->beginFrom(center + QPointF(-0.0012, 0.0007));
    QCOMPARE(planner->state(), RoutePlanner::PickDestination);
    QTRY_VERIFY_WITH_TIMEOUT(showsTrack(mapImage(window), startFlag), 15000);
    QVERIFY(!showsTrack(mapImage(window), destinationPost));
    planner->choosePoint(center + QPointF(0.0012, -0.0007));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner->points().size() >= 2);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("routePanel"));
    QVERIFY(panel);
    // Keep the same unobstructed map area on both sides of clear.
    panel->setVisible(false);
    QVERIFY(!panel->isVisible());
    map->showLinkedPlace(center, 16);
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001 && qAbs(map->zoom() - 16) < 0.1);
    const auto cameraCenter = map->center();
    const auto zoom = map->zoom();
    const auto azimuth = map->azimuth();
    const auto elevation = map->elevation();
    const auto cameraStable = [&] {
        return QLineF(map->center(), cameraCenter).length() < 0.000001
            && qAbs(map->zoom() - zoom) < 0.001 && qAbs(map->azimuth() - azimuth) < 0.001
            && qAbs(map->elevation() - elevation) < 0.001 && !panel->isVisible();
    };
    QSignalSpy viewportChanges(map, &MapView::viewportChanged);
    QSignalSpy elevationChanges(map, &MapView::elevationChanged);
    const auto color = qRgb(0xef, 0x12, 0xd7);
    const auto hasRouteColor = [color](const QImage &image) {
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const auto pixel = image.pixel(x, y);
                if (qAbs(qRed(pixel) - qRed(color)) < 10 && qAbs(qGreen(pixel) - qGreen(color)) < 10
                    && qAbs(qBlue(pixel) - qBlue(color)) < 10)
                    return true;
            }
        return false;
    };
    QImage before;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        before = mapImage(window);
        return cameraStable() && hasMapDetail(before) && showsTrack(before, color)
            && showsTrack(before, startFlag) && showsTrack(before, destinationPost);
    })(), 15000);

    // Replacing a collection with the same number of flags must refresh their
    // positions, without relying on a camera change to update accepted symbols.
    const auto left = [](const QImage &image) { return image.copy(0, 0, image.width() / 2, image.height()); };
    const auto right = [](const QImage &image) {
        return image.copy(image.width() / 2, 0, image.width() - image.width() / 2, image.height());
    };
    QVERIFY(showsTrack(left(before), startFlag));
    QVERIFY(showsTrack(right(before), destinationPost));
    planner->reverse();
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto image = mapImage(window);
        return cameraStable() && showsTrack(right(image), startFlag)
            && showsTrack(left(image), destinationPost)
            && !showsTrack(left(image), startFlag) && !showsTrack(right(image), destinationPost);
    })(), 15000);

    // The upload-triggered refresh must settle rather than redraw indefinitely.
    QTest::qWait(2000);
    const auto framesBeforeIdle = renderedFrames->load(std::memory_order_relaxed);
    QTest::qWait(1000);
    QVERIFY(renderedFrames->load(std::memory_order_relaxed) - framesBeforeIdle <= 2);

    map->setVisible(false);
    QTest::qWait(500);
    const auto framesWhileHidden = renderedFrames->load(std::memory_order_relaxed);
    QTest::qWait(1000);
    QCOMPARE(renderedFrames->load(std::memory_order_relaxed), framesWhileHidden);
    map->setVisible(true);
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto image = mapImage(window);
        return cameraStable() && showsTrack(right(image), startFlag)
            && showsTrack(left(image), destinationPost);
    })(), 15000);

    // Replace and clear without waiting for the new collection to upload.
    planner->reverse();
    planner->clear();
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(planner->points().isEmpty());
    int clearCaptures = 0;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto image = mapImage(window);
        if (!cameraStable() || !hasMapDetail(image) || hasRouteColor(image)
            || showsTrack(image, startFlag) || showsTrack(image, destinationPost))
            clearCaptures = 0;
        else
            ++clearCaptures;
        return clearCaptures >= 3;
    })(), 15000);
    QVERIFY(cameraStable());
    QVERIFY(viewportChanges.isEmpty());
    QVERIFY(elevationChanges.isEmpty());
    map->m_renderObserver = {};
}

namespace {
struct RoutePointTouch
{
    QQuickWindow *window;
    QPointingDevice *touch;

    QQuickItem *item(const QString &name) const
    {
        return sceneItem(window->contentItem(), name);
    }

    bool operator()(const QString &name, const QString &within = {}) const
    {
        const auto find = [&] {
            if (within.isEmpty())
                return item(name);
            auto *parent = item(within);
            return parent ? sceneItem(parent, name) : nullptr;
        };
        QQuickItem *control = nullptr;
        const auto visible = [&] {
            control = find();
            return control && control->isVisible() && control->isEnabled();
        };
        if (!QTest::qWaitFor(visible)) {
            qWarning() << "Route control did not appear:" << name;
            return false;
        }
        revealControl(control);
        if (window->grabWindow().isNull()) {
            qWarning() << "Empty route frame before tapping" << name;
            return false;
        }
        return CheckedTouch::tapControl(window, touch, find());
    }

    void searchForCoordinates(const QString &coordinates) const
    {
        QTRY_VERIFY(item(QStringLiteral("placeQuery")) && item(QStringLiteral("placeQuery"))->isVisible());
        QVERIFY((*this)(QStringLiteral("placeQuery")));
        QPointer<QQuickItem> query = item(QStringLiteral("placeQuery"));
        if (!query || !query->hasActiveFocus())
            saveScreenshot(window, QStringLiteral("phone-route-endpoint-search-focus.png"));
        QTRY_VERIFY(query && query == item(QStringLiteral("placeQuery")) && query->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const auto character : coordinates) {
            const auto key = character == u'.' ? Qt::Key_Period
                : character == u',' ? Qt::Key_Comma
                : static_cast<Qt::Key>(Qt::Key_0 + character.digitValue());
            QTest::keyClick(window, key);
        }
        QVERIFY(query && query == item(QStringLiteral("placeQuery")));
        QCOMPARE(query->property("text").toString(), coordinates);
        QTRY_VERIFY(item(QStringLiteral("searchResult"))
                    && item(QStringLiteral("searchResult"))->property("placeDetail").toString() == QStringLiteral("Coordinates"));
        QVERIFY((*this)(QStringLiteral("searchResult")));
    }
};
}

void MapViewTest::replacesRouteEndpointsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF oldStart(24.15, 56.92);
    const QPointF oldDestination(24.18, 56.93);
    const QList<QPointF> intermediateStops{{24.16, 56.92}, {24.17, 56.92}};
    QVERIFY(planner->beginThrough({oldStart, intermediateStops.first(), intermediateStops.last(), oldDestination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QSignalSpy selectedTargets(planner, &RoutePlanner::navigationTargetSelected);
    const auto originalRoute = planner->points();

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const RoutePointTouch tap{window, touch};
    const auto choosePoint = [window, &item, &tap](const QString &button, const QString &coordinates) {
        QVERIFY(tap(button));
        QVERIFY(tap(QStringLiteral("routePointSearch")));
        QVERIFY(layersReady(window));
        tap.searchForCoordinates(coordinates);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(item(QStringLiteral("routeStopsPage")));
    };

    const auto from = QStringLiteral("planRouteFrom");
    const auto to = QStringLiteral("planRouteTo");
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.92000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.93000")));
    choosePoint(from, QStringLiteral("56.91,24.14"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.91, 24.14));
    QCOMPARE(history.count(), 0);
    QCOMPARE(planner->points(), originalRoute);
    QVERIFY(tap(QStringLiteral("cancelRouteStops")));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->points(), originalRoute);
    QCOMPARE(planner->stops(), intermediateStops);

    QVERIFY(tap(to));
    QVERIFY(tap(QStringLiteral("routePointAddress")));
    QTRY_COMPARE(map->search()->addressMode(), MapSearch::Address);
    QTRY_VERIFY(item(QStringLiteral("routePointSearchPage")));
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("routePointSearchPage")), "closeRequested"));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    QTRY_VERIFY(item(QStringLiteral("routeStopsPage")));
    QVERIFY(layersReady(window));
    QVERIFY(tap(QStringLiteral("cancelRouteStops")));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->points(), originalRoute);

    choosePoint(to, QStringLiteral("56.94,24.19"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(history.count(), 0);
    const QPointF matchingPoint(24.13, 56.90);
    QVERIFY(history.record(QStringLiteral("Matching route point"), {}, matchingPoint));
    const auto matchingBefore = history.backupEntries();
    QVERIFY(tap(QStringLiteral("replaceRouteStart")));
    QVERIFY(tap(QStringLiteral("routePointSearch")));
    QVERIFY(layersReady(window));
    map->search()->setQuery(QStringLiteral("Matching route point"));
    QTRY_VERIFY(item(QStringLiteral("matchingSearchHistoryEntry")));
    saveScreenshot(window, QStringLiteral("phone-route-matching-history.png"));
    QVERIFY(tap(QStringLiteral("matchingSearchHistoryEntry")));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    QVERIFY(layersReady(window));
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.90, 24.13));
    QCOMPARE(history.backupEntries(), matchingBefore);
    choosePoint(QStringLiteral("replaceRouteStart"), QStringLiteral("56.91,24.14"));
    if (QTest::currentTestFailed())
        return;
    const QPointF namedStop(24.175, 56.925);
    QVERIFY(history.clear());
    QVERIFY(history.record(QStringLiteral("Riverside stop"), {}, namedStop));
    const auto historyBefore = history.backupEntries();
    QVERIFY(tap(QStringLiteral("addRouteStop"), QStringLiteral("routeStopsPage")));
    QVERIFY(tap(QStringLiteral("routePointSearch")));
    QTRY_VERIFY(item(QStringLiteral("placeQuery")));
    QVERIFY(layersReady(window));
    map->search()->setQuery(QString());
    QTRY_VERIFY(item(QStringLiteral("searchHistoryTab")) && item(QStringLiteral("searchHistoryTab"))->isVisible());
    QVERIFY(tap(QStringLiteral("searchHistoryTab")));
    QTRY_VERIFY(item(QStringLiteral("searchHistoryEntry"))
        && item(QStringLiteral("searchHistoryEntry"))->property("text").toString() == QStringLiteral("Riverside stop"));
    saveScreenshot(window, QStringLiteral("phone-route-history-selection.png"));
    QVERIFY(tap(QStringLiteral("searchHistoryEntry")));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    QVERIFY(layersReady(window));
    auto expectedStops = intermediateStops;
    expectedStops.append(namedStop);
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.91, 24.14));
    QCOMPARE(planner->draftDestination(), QGeoCoordinate(56.94, 24.19));
    QCOMPARE(planner->draftStops(), expectedStops);
    QCOMPARE(history.backupEntries(), historyBefore);
    QCOMPARE(planner->points(), originalRoute);
    QVERIFY(selectedTargets.isEmpty());
    saveScreenshot(window, QStringLiteral("phone-route-endpoint-draft.png"));
    QVERIFY(tap(QStringLiteral("applyRouteStops")));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points().first(), QPointF(24.14, 56.91));
    QCOMPARE(planner->points().last(), QPointF(24.19, 56.94));
    QCOMPARE(planner->stops(), expectedStops);
    QCOMPARE(selectedTargets.size(), 2);
    QCOMPARE(selectedTargets.at(0), (QList<QVariant>{QPointF(24.19, 56.94), QString{}, false}));
    QCOMPARE(selectedTargets.at(1), (QList<QVariant>{namedStop, QStringLiteral("Riverside stop"), false}));
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.91000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.94000")));
    QVERIFY(tap(QStringLiteral("reverseRoute")));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.94000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.91000")));

    const auto committedStops = planner->stops();
    choosePoint(QStringLiteral("planRouteAddStop"), QStringLiteral("56.93,24.18"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->stops(), committedStops);
    QCOMPARE(planner->draftStops().size(), committedStops.size() + 1);
    QCOMPARE(planner->draftStops().last(), QPointF(24.18, 56.93));
    QVERIFY(tap(QStringLiteral("cancelRouteStops")));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->stops(), committedStops);
}

void MapViewTest::retainsRoutePointSearchAfterRejectedDuplicateStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF start(24.15, 56.92);
    const QPointF existingStop(24.16, 56.92);
    const QPointF destination(24.18, 56.93);
    QVERIFY(planner->beginThrough({start, existingStop, destination}));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto committedStops = planner->stops();
    const auto committedRoute = planner->points();
    QCOMPARE(committedStops, QList<QPointF>{existingStop});

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    auto *chooser = window->findChild<QObject *>(QStringLiteral("routePointChooser"));
    QVERIFY(chooser);
    auto *chooserContent = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(chooserContent);
    const RoutePointTouch tap{window, touch};

    QVERIFY(tap(QStringLiteral("routeStops")));
    QTRY_VERIFY(item(QStringLiteral("routeStopsPage")));
    QTRY_VERIFY(layersReady(window));
    QVERIFY(tap(QStringLiteral("addRouteStop"), QStringLiteral("routeStopsPage")));
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *searchButton = sceneItem(chooserContent, QStringLiteral("routePointSearch"));
    QVERIFY(searchButton);
    QTRY_VERIFY(searchButton->isVisible() && searchButton->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, searchButton));
    QTRY_VERIFY(item(QStringLiteral("routePointSearchPage")));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item(QStringLiteral("placeQuery")));
    tap.searchForCoordinates(QStringLiteral("56.92000,24.16000"));
    if (QTest::currentTestFailed())
        return;

    auto *page = item(QStringLiteral("routePointSearchPage"));
    QVERIFY(page);
    QTRY_VERIFY(item(QStringLiteral("routePointSearchPage"))->isVisible());
    QObject *errorDialog = nullptr;
    const auto findErrorDialog = [&] {
        for (auto *object : page->findChildren<QObject *>()) {
            if (object->property("title").toString() == QStringLiteral("Cannot add stop")) {
                errorDialog = object;
                if (errorDialog->property("visible").toBool())
                    return true;
            }
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(findErrorDialog(), 5000);
    auto *query = item(QStringLiteral("placeQuery"));
    QVERIFY(query);
    QCOMPARE(query->property("text").toString(), QStringLiteral("56.92000,24.16000"));
    bool hasExplanation = false;
    for (auto *object : errorDialog->findChildren<QObject *>())
        hasExplanation |= object->property("text").toString()
            == QStringLiteral("Choose a different location or reopen route stops.");
    QVERIFY(hasExplanation);
    QCOMPARE(planner->draftStops(), committedStops);
    QCOMPARE(planner->stops(), committedStops);
    QCOMPARE(planner->points(), committedRoute);

    QQmlExpression okExpression(QQmlEngine::contextForObject(errorDialog), errorDialog,
                                QStringLiteral("standardButton(QQC.Dialog.Ok)"));
    auto *okButton = okExpression.evaluate().value<QQuickItem *>();
    QVERIFY2(okButton, qPrintable(okExpression.error().toString()));
    QTRY_VERIFY(okButton->isVisible() && okButton->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, okButton));
    QTRY_VERIFY(!errorDialog->property("visible").toBool());
    QTRY_VERIFY(page->isVisible());
    QTRY_VERIFY(item(QStringLiteral("placeQuery")) && item(QStringLiteral("placeQuery"))->isVisible());
    QCOMPARE(item(QStringLiteral("placeQuery"))->property("text").toString(),
             QStringLiteral("56.92000,24.16000"));
    QCOMPARE(planner->draftStops(), committedStops);
    QCOMPARE(planner->stops(), committedStops);
    QCOMPARE(planner->points(), committedRoute);

    tap.searchForCoordinates(QStringLiteral("56.93500,24.17500"));
    if (QTest::currentTestFailed())
        return;
    const QPointF retryStop(24.175, 56.935);
    QTRY_COMPARE(planner->draftStops(), (QList<QPointF>{existingStop, retryStop}));
    QCOMPARE(planner->stops(), committedStops);
    QCOMPARE(planner->points(), committedRoute);
    QTRY_VERIFY(!item(QStringLiteral("routePointSearchPage")));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
}

namespace {
template<typename Tap>
void editRouteStops(QQuickWindow *window, RoutePlanner *planner, SearchHistory &history,
                    const QList<QPointF> &initialStops, const QList<QPointF> &editedStops,
                    const Tap &tap)
{
    auto *stops = sceneItem(window->contentItem(), QStringLiteral("routeStops"));
    QVERIFY(stops);
    QTRY_VERIFY(stops->isVisible());
    // Let Flow lay the newly visible route buttons out before mapping the tap.
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(stops));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-route-stops.png"));
    auto *earlier = sceneItem(window->contentItem(), QStringLiteral("moveRouteStopUp1"));
    QVERIFY(earlier);
    const auto routeBeforeEdit = planner->points();
    tap(sceneCenter(earlier));
    QTRY_COMPARE(planner->draftStops().first(), initialStops.last());
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    auto *sort = sceneItem(window->contentItem(), QStringLiteral("sortRouteStops"));
    QVERIFY(sort && sort->isEnabled());
    tap(sceneCenter(sort));
    QTRY_COMPARE(planner->draftStops(), initialStops);
    saveScreenshot(window, QStringLiteral("phone-sorted-route-stops.png"));
    const auto remove = [window] { return sceneItem(window->contentItem(), QStringLiteral("removeRouteStop0")); };
    QTRY_VERIFY(remove() && remove()->isVisible());
    tap(sceneCenter(remove()));
    QTRY_COMPARE(planner->draftStops(), QList<QPointF>{initialStops.last()});
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    QTRY_VERIFY(!sort->isEnabled());
    auto *cancel = sceneItem(window->contentItem(), QStringLiteral("cancelRouteStops"));
    QVERIFY(cancel);
    tap(sceneCenter(cancel));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    tap(sceneCenter(stops));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    QVERIFY(layersReady(window));
    auto *stopsPage = sceneItem(window->contentItem(), QStringLiteral("routeStopsPage"));
    auto *addStop = sceneItem(stopsPage, QStringLiteral("addRouteStop"));
    QVERIFY(addStop && addStop->isVisible());
    tap(sceneCenter(addStop));
    QQuickItem *searchPoint = nullptr;
    QTRY_VERIFY((searchPoint = sceneItem(window->contentItem(), QStringLiteral("routePointSearch")))
                && searchPoint->isVisible());
    tap(sceneCenter(searchPoint));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    QVERIFY(layersReady(window));
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(query && query->isVisible());
    tap(sceneCenter(query));
    QTRY_VERIFY(query->hasActiveFocus());
    for (const auto key : {Qt::Key_5, Qt::Key_6, Qt::Key_Period, Qt::Key_9, Qt::Key_2, Qt::Key_5,
                           Qt::Key_Comma, Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1,
                           Qt::Key_6, Qt::Key_6})
        QTest::keyClick(window, key);
    const auto result = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchResult")); };
    QTRY_VERIFY(result() && result()->isVisible()
                && result()->property("placeDetail").toString() == QStringLiteral("Coordinates"));
    tap(sceneCenter(result()));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    QVERIFY(layersReady(window));
    const auto addedStop = editedStops.last();
    QTRY_COMPARE(planner->draftStops(), (QList<QPointF>{initialStops.first(), initialStops.last(), addedStop}));
    QCOMPARE(history.count(), 0);
    earlier = sceneItem(stopsPage, QStringLiteral("moveRouteStopUp2"));
    QVERIFY(earlier && earlier->isVisible());
    tap(sceneCenter(earlier));
    QTRY_COMPARE(planner->draftStops(), (QList<QPointF>{initialStops.first(), addedStop, initialStops.last()}));
    auto *removeLast = sceneItem(stopsPage, QStringLiteral("removeRouteStop2"));
    QVERIFY(removeLast && removeLast->isVisible());
    tap(sceneCenter(removeLast));
    QTRY_COMPARE(planner->draftStops(), editedStops);
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    saveScreenshot(window, QStringLiteral("phone-edited-route-stops.png"));
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyRouteStops"));
    QVERIFY(apply);
    tap(sceneCenter(apply));
    QTRY_COMPARE(planner->stops(), editedStops);
    QTRY_VERIFY_WITH_TIMEOUT(planner->state() == RoutePlanner::Ready, 15000);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
}

void checkDirectionsPdf(RoutePlanner *planner, const QTemporaryDir &directory)
{
    QFile pdf(directory.filePath(QStringLiteral("Riga ride.pdf")));
    QVERIFY(!planner->exportDirections(QUrl(QStringLiteral("https://example.invalid/route.pdf"))));
    QVERIFY(!planner->exportDirections(QUrl::fromLocalFile(directory.path())));
    QVERIFY(planner->exportDirections(QUrl::fromLocalFile(pdf.fileName())));
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const auto pdfBytes = pdf.readAll();
    QVERIFY(pdfBytes.startsWith("%PDF-"));
    QVERIFY(pdfBytes.trimmed().endsWith("%%EOF"));
}

void checkSavedRoute(const QTemporaryDir &directory, const QList<QPointF> &editedStops, const QPointF &end)
{
    const auto path = directory.filePath(QStringLiteral("Riga ride.gpx"));
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    QCOMPARE(document->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(document->tracks.size(), 1);
    QCOMPARE(document->tracks.first()->name, QStringLiteral("Riga ride"));
    QCOMPARE(document->points.size(), editedStops.size() + 1);
    for (qsizetype i = 0; i < editedStops.size(); ++i) {
        const auto stop = document->points.at(i)->position;
        QVERIFY(QLineF(QPointF(stop.longitude, stop.latitude), editedStops.at(i)).length() < 0.00001);
    }
    const auto destination = document->points.last()->position;
    QVERIFY(QLineF(QPointF(destination.longitude, destination.latitude), end).length() < 0.00001);
    for (const auto &segment : document->tracks.first()->segments) {
        QVERIFY(!segment->routeTypes.isEmpty());
        QVERIFY(!segment->routeSegments.isEmpty());
        int pointIndex = 0;
        for (const auto &bundle : segment->routeSegments) {
            QCOMPARE(bundle->startTrackPointIndex.toInt(), pointIndex);
            QVERIFY(bundle->length.toInt() > 0);
            pointIndex += bundle->length.toInt() - 1;
        }
        QCOMPARE(pointIndex + 1, segment->points.size());
    }
    const auto savedRoute = RouteProvider::followTrack({document, 0}, {}, QStringLiteral("car"));
    QVERIFY2(savedRoute.error.isEmpty(), qPrintable(savedRoute.error));
    QVERIFY(savedRoute.duration > 0);
    QVERIFY(!savedRoute.steps.isEmpty());
    for (const auto &step : savedRoute.steps)
        QCOMPARE(savedRoute.points.at(step.pointIndex), step.location);
}

void checkRouteSaveConflicts(RoutePlanner *planner, Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(!planner->saveTrack(&tracks, QStringLiteral("../escape"), true));
    QVERIFY(!planner->saveTrack(&tracks, QStringLiteral("Riga ride"), true));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(Tracks(directory.path()).visibleSegments().isEmpty());

    const auto protectedPath = directory.filePath(QStringLiteral("protected"));
    QVERIFY2(MapDownloadFixtures::writeFile(protectedPath, QByteArrayLiteral("keep")),
             "Could not create symlink target");
    const auto linkPath = directory.filePath(QStringLiteral("Linked route.gpx"));
    QVERIFY2(QFile::link(protectedPath, linkPath), "Could not create route destination symlink");
    QSignalSpy countChanges(&tracks, &Tracks::countChanged);
    QVERIFY2(!planner->saveTrack(&tracks, QStringLiteral("Linked route"), true),
             "Saving must refuse an existing destination symlink");
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(countChanges.size(), 0);
    QVERIFY(QFileInfo(linkPath).isSymLink());
    QFile protectedFile(protectedPath);
    QVERIFY(protectedFile.open(QIODevice::ReadOnly));
    QCOMPARE(protectedFile.readAll(), QByteArrayLiteral("keep"));
}
}

void MapViewTest::plansRouteWithTouch()
{
    checkRoutePanelSwipes();
    if (QTest::currentTestFailed())
        return;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    QSettings settings(directory.filePath(QStringLiteral("widget-settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), start).length() < 0.00001);

    auto *planner = map->routePlanner();
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("streetName"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("time_to_intermediate"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("routeAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(sceneCenter(map));
    QTRY_COMPARE(planner->state(), RoutePlanner::PickDestination);
    map->showPlace(end);
    QTRY_VERIFY(QLineF(map->center(), end).length() < 0.00001);
    tap(sceneCenter(map));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(!planner->points().isEmpty());
    QVERIFY(!planner->summary().isEmpty());
    QTRY_VERIFY(showsRoute(mapImage(window)));
    saveScreenshot(window, QStringLiteral("phone-route.png"));

    const auto original = planner->points();
    QCOMPARE(planner->navigationTargets().size(), 1);
    const auto originalDestination = planner->navigationTargets().last();
    QList<QPointF> selectedStops;
    for (const auto index : {original.size() / 3, 2 * original.size() / 3}) {
        map->showPlace(original.at(index));
        const auto center = sceneCenter(map);
        QTest::touchEvent(window, touch).press(0, center, window);
        const auto panel = [window] { return sceneItem(window->contentItem(), QStringLiteral("placePanel")); };
        QTRY_VERIFY(panel() && panel()->isVisible());
        QTest::touchEvent(window, touch).release(0, center, window);
        auto *place = panel();
        QVERIFY(place);
        const auto selected = place->property("location").toPointF();
        QVERIFY(!selectedStops.contains(selected));
        selectedStops.append(selected);
        tapPlaceAction(window, touch, "addRouteStop");
        if (QTest::currentTestFailed())
            return;
        QQuickItem *insertLast = nullptr;
        QTRY_VERIFY((insertLast = sceneItem(window->contentItem(), QStringLiteral("insertLastStop")))
                    && insertLast->isVisible());
        tap(sceneCenter(insertLast));
        QTRY_COMPARE(planner->stops(), selectedStops);
        QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
        QCOMPARE(planner->navigationTargets(), selectedStops + QList<QPointF>{originalDestination});
    }
    QCOMPARE(planner->stops().size(), 2);
    const auto initialStops = planner->stops();
    const QPointF addedStop(24.166, 56.925);
    const QList<QPointF> editedStops{initialStops.first(), addedStop};
    editRouteStops(window, planner, history, initialStops, editedStops, tap);
    if (QTest::currentTestFailed())
        return;

    auto *guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance);
    tap(sceneCenter(guidance));
    QTRY_VERIFY(planner->guiding());
    QCOMPARE(source->starts, 1);
    source->report(planner->points().first(), 1);
    QTRY_VERIFY(planner->guidance() != QStringLiteral("Waiting for your location…"));
    auto *streetName = sceneItem(window->contentItem(), QStringLiteral("navigationStreetName"));
    QVERIFY(streetName);
    QTRY_VERIFY(streetName->isVisible());
    QVERIFY(!streetName->property("text").toString().isEmpty());
    QCOMPARE(streetName->property("text").toString(),
             planner->navigation().value(QStringLiteral("streetName")).toString());
    auto *next = sceneItem(window->contentItem(), QStringLiteral("nextNavigationTurn"));
    QVERIFY(next);
    QTRY_VERIFY(next->isVisible());
    auto *following = sceneItem(window->contentItem(), QStringLiteral("followingNavigationTurn"));
    QVERIFY(following);
    QTRY_VERIFY(following->isVisible());
    const auto *nextAccessible = QAccessible::queryAccessibleInterface(next);
    const auto *followingAccessible = QAccessible::queryAccessibleInterface(following);
    QVERIFY(nextAccessible && followingAccessible);
    QCOMPARE(nextAccessible->role(), QAccessible::Button);
    QCOMPARE(followingAccessible->role(), QAccessible::StaticText);
    const auto nextName = nextAccessible->text(QAccessible::Name);
    const auto followingName = followingAccessible->text(QAccessible::Name);
    QVERIFY(nextName.startsWith(QStringLiteral("Next maneuver: ")));
    QVERIFY(followingName.startsWith(QStringLiteral("Following maneuver: ")));
    QVERIFY(nextName.contains(next->property("instruction").toString()));
    QVERIFY(followingName.contains(following->property("instruction").toString()));
    QSignalSpy repeatSpeech(planner, &RoutePlanner::speak);
    QSignalSpy repeatCommands(planner, &RoutePlanner::speakCommands);
    QSignalSpy repeatRequested(next, SIGNAL(repeatRequested()));
    QVERIFY(repeatRequested.isValid());
    QVERIFY(!planner->voiceMuted());
    QVERIFY(planner->voiceProvider() != QStringLiteral("disabled"));
    // Let the guidance layout render before sampling the turn's touch point.
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-repeat-before-touch.png"));
    for (int count = 1; count <= 2; ++count) {
        QTRY_VERIFY(next->isVisible() && next->property("repeatEnabled").toBool());
        const auto point = sceneCenter(next);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        tap(point);
        QTRY_COMPARE(repeatRequested.count(), count);
        QTRY_COMPARE(repeatSpeech.count() + repeatCommands.count(), count);
        QTest::qWait(250); // Catch late duplicate requests or speech from this tap.
        QCOMPARE(repeatRequested.count(), count);
        QCOMPARE(repeatSpeech.count() + repeatCommands.count(), count);
        saveScreenshot(window, count == 1 ? QStringLiteral("phone-repeat-after-first-touch.png")
                                          : QStringLiteral("phone-repeat-after-second-touch.png"));
    }
    auto *eta = sceneItem(window->contentItem(), QStringLiteral("navigationTime"));
    QVERIFY(eta);
    QTRY_VERIFY(eta->isVisible());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("navigationSpeed"))->property("text").toString(),
             QStringLiteral("9 km/h"));
    profiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("navigationSpeed"))->property("text").toString(),
                 QStringLiteral("6 mph"));
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-guidance.png"));
    auto *intermediateEta = sceneItem(window->contentItem(), QStringLiteral("navigationIntermediateTime"));
    QVERIFY(intermediateEta);
    QTRY_VERIFY(intermediateEta->isVisible());
    const auto intermediateArrival = planner->navigation().value(QStringLiteral("intermediateArrival")).toString();
    const auto intermediateTimeLeft = planner->navigation().value(QStringLiteral("intermediateTimeLeft")).toString();
    QVERIFY(!intermediateArrival.isEmpty());
    QVERIFY(!intermediateTimeLeft.isEmpty());
    QVERIFY(intermediateArrival != intermediateTimeLeft);
    QVERIFY(planner->showIntermediateArrivalTime());
    QCOMPARE(intermediateEta->property("text").toString(), intermediateArrival);
    auto *intermediateAccessible = QAccessible::queryAccessibleInterface(intermediateEta);
    QVERIFY(intermediateAccessible);
    QCOMPARE(intermediateAccessible->role(), QAccessible::Button);
    QVERIFY(intermediateAccessible->text(QAccessible::Name).contains(intermediateArrival));
    QSignalSpy intermediateTimeChanges(planner, &RoutePlanner::showIntermediateArrivalTimeChanged);
    tap(sceneCenter(intermediateEta));
    QTRY_VERIFY(!planner->showIntermediateArrivalTime());
    QTRY_COMPARE(intermediateEta->property("text").toString(), intermediateTimeLeft);
    QTRY_COMPARE(intermediateTimeChanges.count(), 1);
    QVERIFY(intermediateAccessible->text(QAccessible::Name).contains(intermediateTimeLeft));
    QTest::qWait(250);
    QCOMPARE(intermediateTimeChanges.count(), 1);
    tap(sceneCenter(intermediateEta));
    QTRY_VERIFY(planner->showIntermediateArrivalTime());
    QTRY_COMPARE(intermediateEta->property("text").toString(), intermediateArrival);
    QTRY_COMPARE(intermediateTimeChanges.count(), 2);
    QTest::qWait(250);
    QCOMPARE(intermediateTimeChanges.count(), 2);
    window->resize(1000, 720);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("desktop-guidance.png"));
    window->resize(390, 360);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-guidance-constrained-height.png"));
    window->resize(390, 720);
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(planner->showArrivalTime());
    tap(sceneCenter(eta));
    QTRY_VERIFY(!planner->showArrivalTime());
    QTRY_VERIFY(eta->property("text").toString().endsWith(QStringLiteral("min")));
    tap(sceneCenter(eta));
    QTRY_VERIFY(planner->showArrivalTime());
    QVERIFY(profiles.moveWidget(QStringLiteral("followingTurn"), -1));
    QTRY_VERIFY(following->y() < next->y());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("followingTurn"), false));
    QTRY_VERIFY(!following->isVisible());
    profiles.resetWidgets();
    QTRY_VERIFY(following->isVisible() && following->y() > next->y());
    auto *voice = sceneItem(window->contentItem(), QStringLiteral("routeVoice"));
    QVERIFY(voice && voice->isVisible());
    tap(sceneCenter(voice));
    QTRY_VERIFY(planner->voiceMuted());
    QCOMPARE(voice->property("text").toString(), QStringLiteral("Unmute"));
    tap(sceneCenter(voice));
    QTRY_VERIFY(!planner->voiceMuted());
    guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance && guidance->isVisible());
    tap(sceneCenter(guidance));
    QTRY_VERIFY(!planner->guiding());
    QTRY_VERIFY(!streetName->isVisible());
    QVERIFY(planner->guidance().isEmpty());

    auto *directions = sceneItem(window->contentItem(), QStringLiteral("routeDirections"));
    QVERIFY(directions);
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-directions.png"));

    const auto firstStep = planner->steps().first().toMap();
    QVERIFY(firstStep.value(QStringLiteral("duration")).toDouble() > 0);
    QVERIFY(!firstStep.value(QStringLiteral("description")).toString().isEmpty());
    const auto *description = sceneItem(window->contentItem(), QStringLiteral("routeDirectionDescription-0"));
    QVERIFY(description && description->isVisible());
    QCOMPARE(description->property("text").toString(), firstStep.value(QStringLiteral("description")).toString());
    QVERIFY(firstStep.value(QStringLiteral("caption")).toString().contains(
        firstStep.value(QStringLiteral("description")).toString().section(QStringLiteral(" · "), -1)));
    const auto firstLocation = firstStep.value(QStringLiteral("location")).toPointF();
    map->showLinkedPlace(end, 10);
    QTRY_VERIFY(qAbs(map->zoom() - 10) < 0.1);
    const auto firstDirection = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routeDirectionRow-0"));
    };
    QTRY_VERIFY(firstDirection() && firstDirection()->isVisible());
    tap(sceneCenter(firstDirection()));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), firstLocation).length() < 0.00001);
    QVERIFY(qAbs(map->zoom() - 10) < 0.1);
    saveScreenshot(window, QStringLiteral("phone-direction-on-map.png"));

    QTRY_VERIFY(directions->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QVERIFY(layersReady(window));
    map->showLinkedPlace(end, 17);
    QTRY_VERIFY(qAbs(map->zoom() - 17) < 0.1);
    QTRY_VERIFY(firstDirection() && firstDirection()->isVisible());
    tap(sceneCenter(firstDirection()));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), firstLocation).length() < 0.00001);
    QVERIFY(qAbs(map->zoom() - 17) < 0.1);
    QTRY_VERIFY(directions->isVisible());
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QVERIFY(layersReady(window));
    auto *exportAction = window->findChild<QObject *>(QStringLiteral("exportDirectionsAction"));
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("directionsExport"));
    QVERIFY(exportAction && exportPicker);
    QVERIFY(QMetaObject::invokeMethod(exportAction, "trigger"));
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());

    checkDirectionsPdf(planner, directory);
    if (QTest::currentTestFailed())
        return;
    auto *saveAction = window->findChild<QObject *>(QStringLiteral("saveRouteAction"));
    QVERIFY(saveAction);
    QVERIFY(QMetaObject::invokeMethod(saveAction, "trigger"));
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    auto *name = item(QStringLiteral("routeTrackName"));
    QVERIFY(name);
    QTRY_VERIFY(name->isVisible());
    QVERIFY(!name->property("text").toString().isEmpty());
    name->setProperty("text", QStringLiteral("Riga ride"));

    auto *show = item(QStringLiteral("showSavedRoute"));
    QVERIFY(show);
    QVERIFY(show->property("checked").toBool());
    tap(sceneCenter(show));
    QTRY_VERIFY(!show->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-save-route.png"));
    auto *save = item(QStringLiteral("saveRouteButton"));
    QVERIFY(save);
    tap(sceneCenter(save));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!name->isVisible());
    QVERIFY(tracks.visibleSegments().isEmpty());

    checkSavedRoute(directory, editedStops, end);
    if (QTest::currentTestFailed())
        return;
    checkRouteSaveConflicts(planner, tracks, directory);
    if (QTest::currentTestFailed())
        return;

    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(tracksAction);
    QVERIFY(QMetaObject::invokeMethod(tracksAction, "trigger"));
    QTRY_VERIFY(item(QStringLiteral("trackEntry")));
    QVERIFY(layersReady(window));
    auto *entry = item(QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(item(QStringLiteral("trackOverviewPage")));
    QVERIFY(layersReady(window));
    auto *duration = item(QStringLiteral("trackDuration"));
    QVERIFY(duration && duration->isVisible());
    QVERIFY(tracks.overview(0).value(QStringLiteral("duration")).toDouble() > 0);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("waypoints")).toList().size(), editedStops.size() + 1);
    saveScreenshot(window, QStringLiteral("phone-track-overview.png"));
    auto *showTrack = item(QStringLiteral("showTrackOnMap"));
    QVERIFY(showTrack && showTrack->isVisible());
    tap(sceneCenter(showTrack));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty());
    const auto center = tracks.bounds(0).center();
    QTRY_VERIFY(QLineF(map->center(), QPointF(center.longitude(), center.latitude())).length() < 0.0001);
    QTRY_VERIFY(!item(QStringLiteral("trackOverviewPage")));
    QVERIFY(!Tracks(directory.path()).visibleSegments().isEmpty());
}
