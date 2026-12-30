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
    QVERIFY(tap(QStringLiteral("addRouteStop"), QStringLiteral("routeStopsPage")));
    QVERIFY(tap(QStringLiteral("routePointSearch")));
    QTRY_VERIFY(item(QStringLiteral("routePointSearchPage")));
    auto *searchBack = window->findChild<QObject *>(QStringLiteral("closeSearchAction"));
    QVERIFY(searchBack);
    QCOMPARE(searchBack->property("text").toString(), QStringLiteral("Back to route stops"));
    QVERIFY(QMetaObject::invokeMethod(searchBack, "trigger"));
    QTRY_VERIFY(!item(QStringLiteral("routePointSearchPage")));
    QCOMPARE(planner->draftStops(), expectedStops);
    auto *stopsBack = window->findChild<QObject *>(QStringLiteral("closeRouteStops"));
    QVERIFY(stopsBack);
    QCOMPARE(stopsBack->property("text").toString(), QStringLiteral("Discard and return to map"));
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
    stopsBack = window->findChild<QObject *>(QStringLiteral("closeRouteStops"));
    QVERIFY(stopsBack);
    QVERIFY(QMetaObject::invokeMethod(stopsBack, "trigger"));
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
