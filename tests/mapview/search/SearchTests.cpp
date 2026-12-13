#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/PoiConditions.h"
#include "search/PoiTypePhrase.h"
#include "search/CoordinateFormats.h"
#include "desktop/GeoLink.h"
#include "search/SearchHistory.h"
#include "search/MapSearch.h"
#include "search/NavigationHistoryRecorder.h"
#include "map/MapSession.h"
#include "routing/RoutePoiCorridor.h"
#include "routing/RoutePlaces.h"
#include "settings/ApplicationProfiles.h"
#include "settings/UnitFormatter.h"
#include "editing/OsmPoiEdits.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QDir>
#include <QFile>
#include <QGeoCoordinate>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtTest>

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <algorithm>
#include <limits>
#include <zlib.h>

using namespace MapViewTestSupport;

namespace {
QUrl searchMap(const QString &fixture, const QTemporaryDir &directory)
{
    QFile destination(directory.filePath(fixture + QStringLiteral(".obf")));
    if (!destination.open(QIODevice::WriteOnly))
        return {};
    const auto source = QFile::encodeName(QDir(QStringLiteral(OSMLIN_SEARCH_FIXTURES))
        .filePath(fixture + QStringLiteral(".obf.gz")));
    auto gzip = gzopen(source.constData(), "rb");
    if (!gzip)
        return {};
    char buffer[8192];
    bool ok = true;
    int bytes = 0;
    while ((bytes = gzread(gzip, buffer, sizeof(buffer))) > 0) {
        ok = destination.write(buffer, bytes) == bytes;
        if (!ok)
            break;
    }
    const int closeResult = gzclose(gzip);
    if (!ok || bytes < 0 || closeResult != Z_OK || !destination.flush())
        return {};
    return QUrl::fromLocalFile(destination.fileName());
}
}

void MapViewTest::searchesPlusCodeLocalitiesInObf()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // OsmAnd's olc.json pairs this OBF with the Kyiv, Sintra and Orlando queries.
    const auto file = searchMap(QStringLiteral("olc"), directory);
    QVERIFY(file.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(file.toLocalFile()));
    MapSearch search;
    const QPointF origin(37.62940, 55.75138);
    search.setCenter(origin);
    search.setCollection(collection);
    const auto locationRole = search.roleNames().key("placeLocation");
    const auto checkLocation = [&](const QPointF &expected) {
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 1);
        const auto location = search.data(search.index(0), locationRole).toPointF();
        QVERIFY2(QLineF(location, expected).length() < 0.0001, qPrintable(search.query()));
        QVERIFY(!search.canSearchMore());
    };

    search.setQuery(QStringLiteral("CGP5+95 Киев"));
    checkLocation(QPointF(30.50794, 50.43594));
    search.setQuery(QStringLiteral("QJRC+67 Sintra, Portugal"));
    checkLocation(QPointF(-9.37931, 38.79056));
    search.setQuery(QStringLiteral("9GWW+V2 Orlando, Florida, USA"));
    checkLocation(QPointF(-81.45494, 28.39719));

    const auto shortCode = QStringLiteral("QJRC+67");
    const auto fallback = CoordinateFormats::recoverShortPlusCode(shortCode, origin);
    QVERIFY(fallback);
    QObject outerSearch;
    const QPointF locationOrigin(77.18, 28.57);
    search.beginOriginSession(&outerSearch, locationOrigin, false);
    search.setQuery(shortCode + QStringLiteral(" nonexistentlocality"));
    checkLocation(*fallback);
    QCOMPARE(search.resultOrigin(), locationOrigin);
    QVERIFY(!search.resultUsesMapCenter());

    const QPointF movedCenter(-9.39, 38.80);
    search.setCenter(movedCenter);
    const auto movedFallback = CoordinateFormats::recoverShortPlusCode(shortCode, movedCenter);
    QVERIFY(movedFallback);
    QVERIFY(*movedFallback != *fallback);
    checkLocation(*movedFallback);
    QCOMPARE(search.resultOrigin(), locationOrigin);
    {
        QObject nestedSearch;
        search.beginOriginSession(&nestedSearch, movedCenter, true);
        search.searchAround(&outerSearch, origin, true);
        checkLocation(*movedFallback);
        QCOMPARE(search.resultOrigin(), movedCenter);
        QVERIFY(search.resultUsesMapCenter());
    }
    checkLocation(*movedFallback);
    QCOMPARE(search.resultOrigin(), locationOrigin);
    QVERIFY(!search.resultUsesMapCenter());

    search.setCollection(nullptr);
    search.setQuery(QStringLiteral("9GWW+V2 Orlando, Florida, USA"));
    const auto withoutMaps = CoordinateFormats::recoverShortPlusCode(QStringLiteral("9GWW+V2"), movedCenter);
    QVERIFY(withoutMaps);
    checkLocation(*withoutMaps);

    // Destroying an inactive outer page must not change the inner origin or
    // restore the destroyed page when the inner page later closes.
    MapSearch controlled;
    controlled.setCenter(origin);
    controlled.setQuery(QStringLiteral("51.5, -0.1"));
    auto outer = std::make_unique<QObject>();
    auto inner = std::make_unique<QObject>();
    controlled.beginOriginSession(outer.get(), locationOrigin, false);
    controlled.beginOriginSession(inner.get(), movedCenter, true);
    QCOMPARE(controlled.resultOrigin(), movedCenter);
    QVERIFY(controlled.resultUsesMapCenter());
    outer.reset();
    QCOMPARE(controlled.resultOrigin(), movedCenter);
    QVERIFY(controlled.resultUsesMapCenter());
    inner.reset();
    QCOMPARE(controlled.resultOrigin(), origin);
    QVERIFY(controlled.resultUsesMapCenter());
}

void MapViewTest::selectsInitialSearchOriginWithDeviceFix()
{
    auto *source = new TestPositionSource;
    MapLocation locationSource(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("location"), QVariant::fromValue(&locationSource)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.159547, 56.92607)).length() < 0.00001);
    QVERIFY(!locationSource.following());
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action);
    const auto center = map->center();
    const QGeoCoordinate geoCenter(center.y(), center.x());
    const auto checkOrigin = [&](const QPointF &fix, int seconds, bool expectMapCenter) {
        source->report(fix, seconds, 10, 0);
        QTRY_COMPARE(locationSource.deviceCoordinate(), QGeoCoordinate(fix.y(), fix.x(), 35));
        QVERIFY(!locationSource.following());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        auto *page = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
        QVERIFY(page && page->isVisible());
        QTRY_VERIFY(!map->search()->busy());
        QCOMPARE(map->search()->resultUsesMapCenter(), expectMapCenter);
        QCOMPARE(map->search()->resultOrigin(), expectMapCenter ? center : fix);
        QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
        waitForLayers(window);
    };
    const auto nearGeo = geoCenter.atDistanceAndAzimuth(40, 0);
    const auto farGeo = geoCenter.atDistanceAndAzimuth(60, 0);
    QVERIFY(geoCenter.distanceTo(nearGeo) < 50);
    QVERIFY(geoCenter.distanceTo(farGeo) > 50);
    checkOrigin(QPointF(nearGeo.longitude(), nearGeo.latitude()), 1, false);
    checkOrigin(QPointF(farGeo.longitude(), farGeo.latitude()), 2, true);
}

void MapViewTest::searchesOfflineMapsOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("a13"), directory);
    QVERIFY(file.isLocalFile());
    auto *source = new TestPositionSource;
    MapLocation locationSource(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap(), file}},
                                 {QStringLiteral("location"), QVariant::fromValue(&locationSource)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(window->property("profiles").isNull());
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    QTRY_COMPARE(map->openedMaps(), maps);
    map->restoreMaps(maps, QPointF(77.18, 28.57), 14);
    QTRY_VERIFY(QLineF(map->center(), QPointF(77.18, 28.57)).length() < 0.00001);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    const auto queryCenter = sceneCenter(query);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, queryCenter, window);
    QTest::touchEvent(window, touch).release(0, queryCenter, window);
    QTRY_VERIFY(query->hasActiveFocus());
    for (auto key : {Qt::Key_A, Qt::Key_Minus, Qt::Key_1, Qt::Key_3})
        QTest::keyClick(window, key);
    QCOMPARE(map->search()->query().toUpper(), QStringLiteral("A-13"));
    QTRY_VERIFY(!map->search()->busy());
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchResult")); };
    QTRY_VERIFY(row() && row()->isVisible());
    QCOMPARE(row()->property("placeTitle").toString(), QStringLiteral("A-13"));
    QCOMPARE(row()->property("placeDetail").toString(), QStringLiteral("Ramakrishna Puram"));
    const auto location = row()->property("placeLocation").toPointF();
    const auto distance = [&row] {
        auto *result = row();
        return result ? sceneItem(result, QStringLiteral("searchResultDistance")) : nullptr;
    };
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(distance() && distance()->isVisible());
    const auto centerDistance = distance()->property("text").toString();
    QVERIFY(!centerDistance.isEmpty());
    QVERIFY(!item("searchAround")->isVisible());
    source->report({77.18, 29.27}, 1, 10, 0);
    QTRY_VERIFY(item("searchAround")->isVisible());
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    source->report({77.18, 29.29}, 2, 10, 0);
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    tap("searchAround");
    QTRY_VERIFY(item("searchAroundMyLocation") && item("searchAroundMyLocation")->isVisible());
    auto *originMenu = item("searchAround")->findChild<QObject *>(QStringLiteral("searchAroundMenu"));
    QVERIFY(originMenu);
    QTRY_VERIFY(originMenu->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-search-around.png"));
    tap("searchAroundMyLocation");
    QTRY_VERIFY(!map->search()->busy() && !map->search()->resultUsesMapCenter());
    QCOMPARE(map->search()->resultOrigin(), QPointF(77.18, 29.29));
    const QGeoCoordinate destination(location.y(), location.x());
    const auto firstDistance = UnitFormatter::distance(
        QGeoCoordinate(29.29, 77.18).distanceTo(destination), UnitFormatter::KilometersMeters);
    const auto secondDistance = UnitFormatter::distance(
        QGeoCoordinate(29.39, 77.18).distanceTo(destination), UnitFormatter::KilometersMeters);
    QVERIFY(!firstDistance.isEmpty());
    QVERIFY(!secondDistance.isEmpty());
    QVERIFY(firstDistance != secondDistance);
    const auto visibleResultWithDistance = [&](const QString &expected) {
        return row() && row()->isVisible()
            && row()->property("placeTitle").toString() == QStringLiteral("A-13")
            && row()->property("placeLocation").toPointF() == location
            && distance() && distance()->isVisible()
            && distance()->property("text").toString() == expected;
    };
    QTRY_VERIFY(visibleResultWithDistance(firstDistance));
    source->report({77.18, 29.39}, 3, 10, 0);
    QTRY_VERIFY(visibleResultWithDistance(secondDistance));
    QCOMPARE(map->search()->resultOrigin(), QPointF(77.18, 29.29));
    QVERIFY(!map->search()->resultUsesMapCenter());
    tap("searchAround");
    QTRY_VERIFY(item("searchAroundMapCenter") && item("searchAroundMapCenter")->isVisible());
    tap("searchAroundMapCenter");
    QTRY_VERIFY(!map->search()->busy() && map->search()->resultUsesMapCenter());
    QTRY_VERIFY(row() && row()->isVisible() && distance() && distance()->isVisible());
    QCOMPARE(row()->property("placeTitle").toString(), QStringLiteral("A-13"));
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    saveScreenshot(window, QStringLiteral("phone-search.png"));
    const auto position = sceneCenter(row());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    waitForLayers(window);
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(), QStringLiteral("A-13"));
    const auto sharedLocation = GeoLink::parse(panel->property("shareGeoUrl").toString());
    QVERIFY(sharedLocation);
    QCOMPARE(sharedLocation->label, QStringLiteral("A-13"));
    QCOMPARE(sharedLocation->zoom, panel->property("mapZoom").toInt());
    QVERIFY(qAbs(sharedLocation->position.longitude() - location.x()) < 0.00001);
    QVERIFY(qAbs(sharedLocation->position.latitude() - location.y()) < 0.00001);
    const auto shareLink = panel->property("shareMapUrl").toString();
    QVERIFY(shareLink.startsWith(QStringLiteral("https://osmand.net/map?pin=")));
    QVERIFY(shareLink.contains(QStringLiteral("#")));
    QVERIFY(panel->property("shareMessage").toString().contains(QStringLiteral("A-13")));
    panel->setProperty("placeAddress", QString());
    panel->setProperty("detail", QStringLiteral("Category sentinel"));
    QVERIFY(!panel->property("shareMessage").toString().contains(QStringLiteral("Category sentinel")));
    panel->setProperty("placeAddress", QStringLiteral("A-13"));
    QCOMPARE(panel->property("shareMessage").toString().count(QStringLiteral("A-13\n")), 1);
    saveScreenshot(window, QStringLiteral("phone-search-place.png"));
}

void MapViewTest::searchesNearbyPlaceWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("Nearby.gpx")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test</name><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
    file.close();
    Tracks tracks(directory.path());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    const QJsonObject track{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Nearby.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{track}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
        {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
        {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    auto *touch = QTest::createTouchDevice();
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    const auto selected = panel->property("location").toPointF();
    auto outer = std::make_unique<QObject>();
    const QPointF outerOrigin(13, 51);
    QVERIFY(selected != outerOrigin);
    QVERIFY(map->search()->query().isEmpty());
    map->search()->beginOriginSession(outer.get(), outerOrigin, true);
    QTRY_VERIFY(!map->search()->busy()
                && map->search()->resultOrigin() == outerOrigin
                && map->search()->resultUsesMapCenter());
    QVERIFY(selected != map->center());
    tapPlaceAction(window, touch, "searchNearbyPlace");
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-place-nearby-search.png"));
    auto *searchPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(searchPage && searchPage->isVisible());
    QTRY_VERIFY(!map->search()->busy()
                && map->search()->resultOrigin() == selected
                && map->search()->resultUsesMapCenter());
    QVERIFY(selected != map->center());
    QVERIFY(map->search()->query().isEmpty());
    auto *categories = sceneItem(searchPage, QStringLiteral("searchCategories"));
    QVERIFY(categories && categories->property("checked").toBool());
    QVERIFY(!panel->isVisible());
    auto *all = sceneItem(searchPage, QStringLiteral("searchEverywhere"));
    QVERIFY(all && all->isVisible());
    QTest::touchEvent(window, touch).press(0, sceneCenter(all), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(all), window);
    QTRY_VERIFY(all->property("checked").toBool());
    map->search()->setQuery(QStringLiteral("Nearby"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_COMPARE(map->search()->resultOrigin(), selected);
    auto *entry = sceneItem(searchPage, QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY((entry = sceneItem(searchPage, QStringLiteral("matchingSearchHistoryEntry"))) && entry->isVisible());
    revealControl(entry);
    QVERIFY(window->contentItem()->contains(sceneCenter(entry)));
    saveScreenshot(window, QStringLiteral("phone-place-nearby-history.png"));
    QTest::touchEvent(window, touch).press(0, sceneCenter(entry), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(entry), window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("openTrackAnalysis")));
    waitForLayers(window);
    QCOMPARE(map->search()->resultOrigin(), selected);
    auto *back = window->findChild<QObject *>(QStringLiteral("closeTrackOverviewAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QVERIFY(searchPage->isVisible());
    QCOMPARE(map->search()->query(), QStringLiteral("Nearby"));
    QCOMPARE(map->search()->resultOrigin(), selected);
    QVERIFY(QMetaObject::invokeMethod(searchPage, "closeRequested"));
    waitForLayers(window);
    QTRY_VERIFY(!map->search()->busy());
    QTRY_COMPARE(map->search()->resultOrigin(), outerOrigin);
    outer.reset();
    auto *ordinary = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(ordinary && QMetaObject::invokeMethod(ordinary, "trigger"));
    waitForLayers(window);
    auto *ordinaryPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(ordinaryPage && ordinaryPage->isVisible());
    map->search()->setQuery(QStringLiteral("Nearby"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_COMPARE(map->search()->resultOrigin(), map->center());
    QVERIFY(QMetaObject::invokeMethod(ordinaryPage, "closeRequested"));
    waitForLayers(window);
}

void MapViewTest::resolvesNearbyShortPlusCodeAgainstMapCenter()
{
    MapSearch search;
    const QPointF mapCenter(24.159547, 56.92607);
    const QPointF selectedPlace(24.1617, 56.9251);
    const QString shortCode = QStringLiteral("26+3M4");
    const auto expectedMapCenter = CoordinateFormats::recoverShortPlusCode(shortCode, mapCenter);
    const auto expectedSelectedPlace = CoordinateFormats::recoverShortPlusCode(shortCode, selectedPlace);
    QVERIFY(expectedMapCenter);
    QVERIFY(expectedSelectedPlace);
    QVERIFY(*expectedMapCenter != *expectedSelectedPlace);

    search.setCenter(mapCenter);
    QObject nearbyPage;
    // SearchPage.qml passes nearbyOrigin !== null || useMapCenter.
    search.beginOriginSession(&nearbyPage, selectedPlace, true);
    QCOMPARE(search.resultOrigin(), selectedPlace);
    QVERIFY(search.searchUsesMapCenter());
    QCOMPARE(search.coordinateLocation(shortCode).toPointF(), *expectedMapCenter);
    QVERIFY(search.coordinateLocation(shortCode).toPointF() != *expectedSelectedPlace);
}

void MapViewTest::discardsSearchResultsFromReplacedCollection()
{
    MapSearch search;
    search.setQuery(QStringLiteral("unmatched collection fixture"));
    bool publishedStaleResult = false;
    const auto staleTitle = QStringLiteral("Stale worker result");
    const int titleRole = search.roleNames().key("placeTitle");
    connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            if (search.data(search.index(row), titleRole).toString() == staleTitle)
                publishedStaleResult = true;
        }
    });

    // Let the old worker finish only after replacing the collection, so
    // its completion runs while the replacement query is queued.
    search.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
    const auto oldController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> oldWorker;
    oldWorker.start();
    search.m_controller = oldController;
    search.m_worker.setFuture(oldWorker.future());
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    oldWorker.addResult(QList<MapSearch::Result>{{staleTitle, {}, {0, 0}, 0, true}});
    oldWorker.finish();

    QVERIFY(oldController->isAborted());
    QVERIFY(search.busy());
    QTRY_VERIFY(!search.busy());
    QVERIFY(!publishedStaleResult);
    QCOMPARE(search.rowCount(), 0);

    // A changed origin also cancels the worker and queues a replacement.
    QObject owner;
    MapSearch originSearch;
    const QPointF oldOrigin(1, 2);
    const QPointF newOrigin(3, 4);
    originSearch.beginOriginSession(&owner, oldOrigin, true);
    originSearch.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    originSearch.setQuery(QStringLiteral("unmatched origin fixture"));
    originSearch.m_debounce.stop();
    originSearch.m_queued = false;
    const auto originController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> originWorker;
    originWorker.start();
    originSearch.m_controller = originController;
    originSearch.m_runningOrigin = originSearch.searchOrigin();
    originSearch.m_worker.setFuture(originWorker.future());
    bool publishedOldOrigin = false;
    connect(&originSearch, &QAbstractItemModel::modelReset, &originSearch, [&] {
        for (int row = 0; row < originSearch.rowCount(); ++row) {
            if (originSearch.data(originSearch.index(row), titleRole).toString() == staleTitle)
                publishedOldOrigin = true;
        }
    });
    originSearch.searchAround(&owner, newOrigin, false);
    QVERIFY(originController->isAborted());
    QVERIFY(originSearch.m_queued);
    originSearch.m_debounce.stop();
    originSearch.startSearch();
    QVERIFY(originSearch.m_controller == originController);
    originWorker.addResult(QList<MapSearch::Result>{{staleTitle, {}, {0, 0}, 0, true}});
    originWorker.finish();
    QTRY_VERIFY(!originSearch.busy());
    QVERIFY(!publishedOldOrigin);
    QCOMPARE(originSearch.rowCount(), 0);
    QCOMPARE(originSearch.resultOrigin(), newOrigin);
    QVERIFY(!originSearch.resultUsesMapCenter());
}

void MapViewTest::searchRankingStrictOrder()
{
    MapSearch::Result two{QStringLiteral("#2147483648"), {}, {}, 100, true};
    MapSearch::Result ten{QStringLiteral("#10"), {}, {}, 100, true};
    MapSearch::Result unknown{QStringLiteral("#3"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    MapSearch::Result otherUnknown{QStringLiteral("#4"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    QList<MapSearch::Result> ranked;
    for (const auto &candidate : {otherUnknown, ten, unknown, two}) {
        const auto place = std::lower_bound(ranked.begin(), ranked.end(), candidate,
            [](const auto &a, const auto &b) { return a.comesBefore(b); });
        ranked.insert(place, candidate);
    }
    QCOMPARE(ranked.at(0).title, two.title);
    QCOMPARE(ranked.at(1).title, ten.title);
    QCOMPARE(ranked.at(2).title, unknown.title);
    QCOMPARE(ranked.at(3).title, otherUnknown.title);
    for (const auto &a : ranked) {
        QVERIFY(!a.comesBefore(a));
        for (const auto &b : ranked) {
            QVERIFY(!(a.comesBefore(b) && b.comesBefore(a)));
            for (const auto &c : ranked)
                if (a.comesBefore(b) && b.comesBefore(c))
                    QVERIFY(a.comesBefore(c));
        }
    }
}

void MapViewTest::searchesNamedPointsOfInterest()
{
    {
        MapSearch search;
        search.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
        search.setQuery(QStringLiteral("initial query"));
        search.m_debounce.stop();
        search.m_queued = false;
        search.m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
        QPromise<QList<MapSearch::Result>> pending;
        pending.start();
        search.m_worker.setFuture(pending.future());
        bool replaced = false;
        connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
            if (!replaced) {
                replaced = true;
                search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
            }
        });
        QSignalSpy finished(&search.m_worker, &QFutureWatcherBase::finished);
        pending.addResult({MapSearch::Result{QStringLiteral("old result"), {}, {0, 0}, 0, true}});
        pending.finish();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(replaced);
        QVERIFY(search.busy());
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 0);
    }
    MapSearch::Result two{QStringLiteral("#2"), {}, {}, 100, true};
    MapSearch::Result ten{QStringLiteral("#10"), {}, {}, 100, true};
    QVERIFY(two.comesBefore(ten));
    QVERIFY(!ten.comesBefore(two));
    ten.distance = 99;
    QVERIFY(ten.comesBefore(two));
    ten.distance = 100;
    ten.matchedWords = 1;
    QVERIFY(ten.comesBefore(two));
    ten.matchedWords = 0;
    two.title = QStringLiteral("A2");
    QVERIFY(two.comesBefore(ten));
    two.title = QStringLiteral("#2147483648");
    QVERIFY(two.comesBefore(ten));

    MapSearch::Result unknown{QStringLiteral("#3"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    MapSearch::Result otherUnknown{QStringLiteral("#4"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    QVERIFY(ten.comesBefore(unknown));
    QVERIFY(!unknown.comesBefore(ten));
    QVERIFY(unknown.comesBefore(otherUnknown));
    QVERIFY(!unknown.comesBefore(unknown));
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("en_US"))), QStringLiteral("Tourist attraction"));
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("fr_CA"))), QStringLiteral("Attraction touristique"));
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("pl_PL"))), QStringLiteral("Tourist attraction"));
    QCOMPARE(poiTypePhrase(QStringLiteral("unknown_poi_type"), QLocale(QStringLiteral("fr_FR"))), QStringLiteral("Unknown poi type"));
    MapSearch::Result address{QStringLiteral("Station"), {}, {13, 51}, 0, true};
    address.source = MapSearch::Result::Source::Address;
    QVERIFY(address.sameSourcePlace(MapSearch::Result::Source::Address, {13, 51}, QStringLiteral("station")));
    QVERIFY(!address.sameSourcePlace(MapSearch::Result::Source::Poi, {13, 51}, QStringLiteral("station")));
    QVERIFY(!address.sameSourcePlace(MapSearch::Result::Source::Address, {14, 51}, QStringLiteral("station")));
    auto poi = address;
    poi.source = MapSearch::Result::Source::Poi;
    poi.poiCategoryKey = QStringLiteral("transport");
    poi.poiSubtypeKey = QStringLiteral("station");
    poi.poiObjectId = 42;
    const auto duplicate = [&](const QString &category, const QString &subtype, std::optional<quint64> id) {
        return poi.sameSourcePlace(MapSearch::Result::Source::Poi, poi.location, poi.title, category, subtype, id);
    };
    QVERIFY(duplicate(QStringLiteral("transport"), QStringLiteral("platform"), 43));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), 43));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), 42));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), std::nullopt));
    QVERIFY(!duplicate(QStringLiteral("building"), QStringLiteral("historic_building"), 43));
    QVERIFY(duplicate(QStringLiteral("building"), QStringLiteral("historic_building"), 42));
    QVERIFY(duplicate({}, {}, std::nullopt));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(file.isLocalFile());

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(file.toLocalFile()));
    MapSearch search;
    QCOMPARE(search.historyPoiCategory(QStringLiteral("sustenance"), QStringLiteral("parking")),
             QStringLiteral("sustenance"));
    QCOMPARE(search.historyPoiCategory(QStringLiteral("not_a_category"), QStringLiteral("sustenance")),
             QStringLiteral("sustenance"));
    QVERIFY(!search.historyPoiCategory({}, QStringLiteral("parking")).isEmpty());
    QVERIFY(search.historyPoiCategory({}, QStringLiteral("not_a_known_poi_type")).isEmpty());
    const auto parking = search.poiQuery(QStringLiteral("parking"));
    QVERIFY(parking);
    QVERIFY(std::any_of(parking->categories.cbegin(), parking->categories.cend(),
                        [](const auto &types) { return types.contains(QStringLiteral("parking")); }));
    search.setCenter(QPointF(13.73815, 51.04933));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("unsupported previous query"));
    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    const auto role = search.roleNames().key("placeTitle");
    QVERIFY(search.rowCount() > 0);
    bool foundPoi = false;
    for (int row = 0; row < search.rowCount(); ++row)
        foundPoi |= search.data(search.index(row), role).toString().startsWith(QStringLiteral("Biergarten"))
            && !search.data(search.index(row), search.roleNames().key("categorySuggestion")).toBool();
    QVERIFY(foundPoi);
    const auto accessibleBiergartens = MapSearch::readPluginFilters(QStringLiteral("search-test"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("accessible-biergartens")},
                               {QStringLiteral("name"), QStringLiteral("Accessible beer gardens")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("wheelchair:yes")}}});
    QVERIFY(accessibleBiergartens && accessibleBiergartens->size() == 1);
    QVERIFY(accessibleBiergartens->first().name.isEmpty());
    MapSearch filteredSearch;
    filteredSearch.setCenter(QPointF(13.73815, 51.04933));
    filteredSearch.setCollection(collection);
    filteredSearch.setPluginFilters(QStringLiteral("search-test"), *accessibleBiergartens);
    filteredSearch.setCategory(accessibleBiergartens->firstKey());
    QTRY_VERIFY(!filteredSearch.busy());
    // The accessible Stausee result is 49 km from the fixture's search origin.
    while (filteredSearch.searchRadius() < 60'000) {
        QVERIFY(filteredSearch.canSearchMore());
        filteredSearch.searchMore();
        QTRY_VERIFY(!filteredSearch.busy());
    }
    QStringList accessibleNames;
    for (int row = 0; row < filteredSearch.rowCount(); ++row)
        accessibleNames.append(filteredSearch.data(filteredSearch.index(row), role).toString());
    QVERIFY(accessibleNames.contains(QStringLiteral("Biergarten am Stausee")));
    QVERIFY(!accessibleNames.contains(QStringLiteral("Biergarten Elbsegler")));
    // Eiffel's English name is in the OBF name index, not its French native
    // name. This exercises retrieval, rather than only ranking a found POI.
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto paris = std::make_shared<OsmAnd::ObfsCollection>();
    paris->addFile(QFileInfo(eiffel.toLocalFile()));
    MapSearch multilingual;
    multilingual.setCenter(QPointF(2.2945, 48.8584));
    multilingual.setCollection(paris);
    multilingual.setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundTower = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto names = multilingual.osmPoi(row).value(QStringLiteral("names")).toMap();
        if (names.value(QString()).toString() == QLatin1String("Tour Eiffel")
            && names.value(QStringLiteral("en")).toString() == QLatin1String("Eiffel Tower"))
            foundTower = true;
    }
    QVERIFY(foundTower);
    multilingual.setQuery(QString::fromUtf8("Ајфелов торањ"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundAlternate = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto details = multilingual.osmPoi(row);
        if (details.value(QStringLiteral("names")).toMap().value(QString()).toString() == QLatin1String("Tour Eiffel")
            && details.value(QStringLiteral("alternateNames")).toMap().value(QStringLiteral("sr")).toString()
                == QString::fromUtf8("Ајфелов торањ")) {
            foundAlternate = true;
            const auto metadata = multilingual.historyPoiMetadata(row);
            const auto alternate = metadata.value(QStringLiteral("alternateName")).toString();
            QCOMPARE(alternate, QString::fromUtf8("Ајфелов торањ"));
            const auto rawId = metadata.value(QStringLiteral("osmId")).toString().toLongLong();
            QVERIFY(rawId > 0);
            SearchHistory recorded(directory.filePath(QStringLiteral("eiffel-history.json")));
            const auto title = multilingual.data(multilingual.index(row), role).toString();
            const auto detail = multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeDetail")).toString();
            const auto location = multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeLocation")).toPointF();
            QVERIFY(recorded.recordPoi(title, detail, location, metadata));
            SearchHistory reopened(directory.filePath(QStringLiteral("eiffel-history.json")));
            QCOMPARE(reopened.backupEntries().first().toObject().value(QStringLiteral("alternateName")).toString(),
                     alternate);
            QCOMPARE(reopened.backupEntries().first().toObject().value(QStringLiteral("osmId")).toInteger(), rawId);
        }
    }
    QVERIFY(foundAlternate);
    QSettings filterSettings(directory.filePath(QStringLiteral("eiffel-filter.ini")), QSettings::IniFormat);
    multilingual.setSettings(filterSettings);
    const auto filterId = multilingual.saveCustomFilter({}, QStringLiteral("Eiffel lookup"), QStringLiteral("Tourist attraction Q243"),
                                                        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    QVERIFY2(!filterId.isEmpty(), qPrintable(multilingual.filterError()));
    multilingual.setQuery({});
    multilingual.setCategory(filterId);
    QTRY_VERIFY(!multilingual.busy());
    bool foundFiltered = false;
    for (int row = 0; row < multilingual.rowCount(); ++row)
        foundFiltered |= multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QVERIFY(foundFiltered);
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
    const auto frenchId = multilingual.saveCustomFilter({}, QStringLiteral("French Eiffel lookup"),
        QStringLiteral("Attraction touristique Q243"),
        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    multilingual.setCategory(frenchId);
    QTRY_VERIFY(!multilingual.busy());
    bool foundFrench = false;
    for (int row = 0; row < multilingual.rowCount(); ++row)
        foundFrench |= multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QLocale::setDefault(previousLocale);
    QVERIFY(!frenchId.isEmpty());
    QVERIFY(foundFrench);
    multilingual.setCategory({});
    multilingual.setQuery(QStringLiteral("Q243"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundIndexed = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        if (multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            != QLatin1String("Tour Eiffel"))
            continue;
        const auto metadata = multilingual.historyPoiMetadata(row);
        QCOMPARE(metadata.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Q243"));
        SearchHistory history(directory.filePath(QStringLiteral("eiffel-indexed-history.json")));
        QVERIFY(history.recordPoi(multilingual.data(multilingual.index(row), role).toString(),
                                  multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeDetail")).toString(),
                                  multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeLocation")).toPointF(), metadata));
        SearchHistory reloaded(directory.filePath(QStringLiteral("eiffel-indexed-history.json")));
        QCOMPARE(reloaded.backupEntries().first().toObject().value(QStringLiteral("alternateName")).toString(),
                 QStringLiteral("Q243"));
        foundIndexed = true;
    }
    QVERIFY(foundIndexed);
    multilingual.setQuery(QStringLiteral("No such Eiffel landmark 927461"));
    QTRY_VERIFY(!multilingual.busy());
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto names = multilingual.osmPoi(row).value(QStringLiteral("names")).toMap();
        QVERIFY(names.value(QString()).toString() != QLatin1String("Tour Eiffel"));
    }
    QVERIFY(search.canSearchMore());
    const auto namedCount = search.rowCount();
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    QCOMPARE(search.rowCount(), namedCount);
    // Refreshing the same search source keeps the expanded radius.
    search.setCollection(collection);
    QCOMPARE(search.searchRadius(), 20000);
    // A replacement discards the old results before searching the new maps.
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QCOMPARE(search.searchRadius(), 10000);
    const auto categorySuggestionRole = search.roleNames().key("categorySuggestion");
    QVERIFY(search.rowCount() > 0);
    for (int row = 0; row < search.rowCount(); ++row)
        QVERIFY(search.data(search.index(row), categorySuggestionRole).toBool());
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    for (int row = 0; row < search.rowCount(); ++row)
        QVERIFY(search.data(search.index(row), categorySuggestionRole).toBool());
    search.setCollection(collection);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), namedCount);
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    QCOMPARE(search.rowCount(), namedCount);
    // Replacing an in-flight expansion must never restore the old results.
    search.setQuery(QStringLiteral("unsupported query"));
    QCOMPARE(search.searchRadius(), 10000);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("unsupported query"));
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    search.browseAddresses(MapSearch::Address);
    QCOMPARE(search.searchRadius(), 10000);
    for (const auto mode : {MapSearch::Address, MapSearch::City, MapSearch::Postcode}) {
        search.browseAddresses(mode);
        search.setQuery(QStringLiteral("unlikely nonexistent address"));
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 0);
        QVERIFY(search.canSearchMore());
        search.searchMore();
        QCOMPARE(search.searchRadius(), 20000);
        // A new query cancels the expansion and resets its radius.
        search.setQuery(QStringLiteral("another nonexistent address"));
        QCOMPARE(search.searchRadius(), 10000);
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 0);
    }
    search.browseAddresses(MapSearch::Everywhere);
    search.setQuery(QStringLiteral("51.5, -0.1"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 10000);
    search.setCollection({});
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 10000);
    search.setCollection(collection);
    // Android also matches the registry key, even when the displayed title differs.
    search.setQuery(QStringLiteral("sustenance"));
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    bool foundSustenance = false;
    for (int row = 0; row < search.rowCount(); ++row) {
        if (search.data(search.index(row), suggestionRole).toBool()
            && search.data(search.index(row), role).toString() == QStringLiteral("Food and drink"))
            foundSustenance = true;
    }
    QVERIFY(foundSustenance);
    search.setPluginFilters(QStringLiteral("search-test"), {
        {QStringLiteral("test-coffee"), {QStringLiteral("Coffee fixture"), {},
                                         {{QStringLiteral("sustenance"), {}}}, {}}}
    });
    search.setQuery(QStringLiteral("Coffee"));
    int suggestion = -1;
    for (int row = 0; row < search.rowCount(); ++row)
        if (search.data(search.index(row), suggestionRole).toBool()
            && search.data(search.index(row), role).toString() == QStringLiteral("Coffee fixture"))
            suggestion = row;
    QVERIFY(suggestion >= 0);
    search.enterCategorySuggestion(-1);
    QCOMPARE(search.query(), QStringLiteral("Coffee"));
    search.enterCategorySuggestion(suggestion);
    QCOMPARE(search.query(), QString());
    QCOMPARE(search.category(), QStringLiteral("test-coffee"));
    QTRY_VERIFY(!search.busy());
    search.setCategory({});

    search.setQuery({});
    search.setCategory(QStringLiteral("sustenance"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    const auto count = search.rowCount();
    const auto first = search.data(search.index(0), role);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QVERIFY(search.busy());
    QCOMPARE(search.rowCount(), count);
    QCOMPARE(search.data(search.index(0), role), first);
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() >= count);
    for (const int radius : {60000, 120000, 360000, 720000, 2160000}) {
        QVERIFY(search.canSearchMore());
        search.searchMore();
        QCOMPARE(search.searchRadius(), radius);
        QTRY_VERIFY(!search.busy());
    }
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 2160000);
    search.setQuery(QStringLiteral("unsupported query"));
    QCOMPARE(search.searchRadius(), 10000);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);

    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    search.setCollection(collection);
    QCOMPARE(search.searchRadius(), 20000);
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QCOMPARE(search.query(), QStringLiteral("Biergarten"));
    QCOMPARE(search.searchRadius(), 10000);
    QCOMPARE(search.rowCount(), 0);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    search.setCollection(collection);
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
}

void MapViewTest::findsPoisAlongRoute()
{
    const RoutePoiCorridor dateline({{179.997, 0}, {-179.997, 0}}, 100);
    QVERIFY(dateline.containsTile(0, 32768, 16));
    QVERIFY(dateline.containsTile(65535, 32767, 16));
    QVERIFY(dateline.containsTile(0, 16384, 15));
    QVERIFY(dateline.containsTile(131071, 65536, 17));
    QVERIFY(!dateline.containsTile(32768, 32768, 16));
    QVERIFY(!dateline.containsTile(-1, 32768, 16));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(file.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(file.toLocalFile()));
    MapSearch search;
    search.setCenter(QPointF(13.73815, 51.04933));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    const auto locationRole = search.roleNames().key("placeLocation");
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto placeRow = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (!search.data(index, suggestionRole).toBool()
                && !search.data(index, locationRole).toPointF().isNull())
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(placeRow() >= 0);
    const auto location = search.data(search.index(placeRow()), locationRole).toPointF();
    const QList<QPointF> route{location - QPointF(0.001, 0), location + QPointF(0.001, 0)};
    const auto query = search.poiQuery(QStringLiteral("sustenance"));
    QVERIFY(query);
    const auto controller = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto matches = query->alongRoute(route, 100, controller);
    QVERIFY(std::any_of(matches.cbegin(), matches.cend(), [&location](const auto &match) {
        return match.place.location == location && match.deviation < 1;
    }));
    QVERIFY(query->alongRoute({{0, 0}, {0.01, 0}}, 100, controller).isEmpty());
    controller->abort();
    QVERIFY(query->alongRoute(route, 100, controller).isEmpty());

    QSettings settings(directory.filePath(QStringLiteral("route-settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("route-favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    places.setSearch(&search);
    places.setPoiFilter(QStringLiteral("sustenance"));
    places.m_route = route;

    // Hold the old worker at completion, then let its cancellation launch an
    // actual replacement query over the OBF through the normal watcher path.
    places.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto oldController = places.m_poiController;
    QPromise<QList<RouteProximity::Match>> oldWorker;
    oldWorker.start();
    places.m_poiWorker.setFuture(oldWorker.future());
    places.setPoiBusy(true);
    places.queuePoiSearch();
    QVERIFY(oldController->isAborted());
    const auto stale = RouteProximity::find(route, {{QStringLiteral("Stale"), {}, location}}, 100);
    QCOMPARE(stale.size(), 1);
    oldWorker.addResult(stale);
    oldWorker.finish();
    QTRY_VERIFY(!places.poiBusy());
    QVERIFY(!places.m_poiController);
    QVERIFY(std::any_of(places.m_poiMatches.cbegin(), places.m_poiMatches.cend(),
        [&location](const auto &match) { return match.place.location == location; }));
    QVERIFY(std::none_of(places.m_poiMatches.cbegin(), places.m_poiMatches.cend(),
        [](const auto &match) { return match.place.title == QStringLiteral("Stale"); }));
}

void MapViewTest::parsesGeoLinks()
{
    const auto direct = GeoLink::parse(QStringLiteral("geo:56.92607,24.159547?z=12"));
    QVERIFY(direct);
    QCOMPARE(direct->position, QGeoCoordinate(56.92607, 24.159547));
    QCOMPARE(direct->zoom, 12);
    QVERIFY(direct->label.isEmpty() && direct->query.isEmpty());

    const auto named = GeoLink::parse(QStringLiteral("GEO:0,0?q=56.92607%2C24.159547%28River+walk%29"));
    QVERIFY(named);
    QCOMPARE(named->position, direct->position);
    QCOMPARE(named->label, QStringLiteral("River walk"));
    QVERIFY(named->query.isEmpty());

    const auto namedWithPunctuation = GeoLink::parse(
        QStringLiteral("geo:56.92607,24.159547?z=12&q=56.92607%2C24.159547%28River%20%28east%29%20%2B%20park%29"));
    QVERIFY(namedWithPunctuation);
    QCOMPARE(namedWithPunctuation->label, QStringLiteral("River (east) + park"));
    QCOMPARE(namedWithPunctuation->position, direct->position);
    QCOMPARE(namedWithPunctuation->zoom, 12);

    const auto address = GeoLink::parse(QStringLiteral("geo:0,0?q=12+A%2BB%20Street%2C+Riga"));
    QVERIFY(address);
    QCOMPARE(address->query, QStringLiteral("12 A+B Street, Riga"));
    QVERIFY(!GeoLink::parse(QStringLiteral("geo:95,200")));
    QVERIFY(!GeoLink::parse(QStringLiteral("geo:55,z")));
    QVERIFY(!GeoLink::parse(QStringLiteral("https://example.net")));
}

void MapViewTest::opensGeoLinksOnPhone()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF location(24.159547, 56.92607);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, location + QPointF(0.01, 0), 16);
    QVERIFY(map->mapsLoading());

    QVariantMap link{{QStringLiteral("location"), location}, {QStringLiteral("label"), QStringLiteral("River walk")},
                     {QStringLiteral("zoom"), 12}, {QStringLiteral("query"), QString()}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(!map->mapsLoading());
    QTRY_VERIFY(QLineF(map->center(), location).length() < 1e-5);
    QTRY_COMPARE(map->zoom(), 12.0f);
    auto *place = sceneItem(window->contentItem(), QStringLiteral("placeName"));
    QVERIFY(place && place->isVisible());
    QCOMPARE(place->property("text").toString(), QStringLiteral("River walk"));
    saveScreenshot(window, QStringLiteral("phone-geo-link.png"));

    link[QStringLiteral("query")] = QStringLiteral("Riga");
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    QCOMPARE(map->search()->query(), QStringLiteral("Riga"));
    QVERIFY(!place->isVisible());
}

void MapViewTest::parsesNavigationLinks()
{
    const auto link = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map/navigate?start=55.5%2C24.5&end=56%2C25&profile=bicycle"
        "&via=55.6%2C24.6%3Bbad%2C24%3B55.8%2C24.8&params=short_way%2Cwidth%3D1.2%2Cheight_obstacles%3Afalse"
        "#14/55.5/24.5")));
    QVERIFY(link);
    QCOMPARE(link->start, QGeoCoordinate(55.5, 24.5));
    QCOMPARE(link->end, QGeoCoordinate(56, 25));
    QCOMPARE(link->profile, QStringLiteral("bicycle"));
    QCOMPARE(link->stops, QList<QGeoCoordinate>({{55.6, 24.6}, {55.8, 24.8}}));
    QCOMPARE(link->parameters.size(), 3);
    QCOMPARE(link->parameters[0], qMakePair(QStringLiteral("short_way"), QStringLiteral("true")));
    QCOMPARE(link->parameters[1], qMakePair(QStringLiteral("width"), QStringLiteral("1.2")));
    QCOMPARE(link->parameters[2], qMakePair(QStringLiteral("height_obstacles"), QStringLiteral("false")));

    const auto noStart = NavigationLink::parse(QUrl(QStringLiteral(
        "http://www.osmand.net/map?end=0,0&start=91,25&via=55,24,1")));
    QVERIFY(noStart);
    QCOMPARE(noStart->end, QGeoCoordinate(0, 0));
    QVERIFY(!noStart->start.isValid() && noStart->stops.isEmpty());
    QVERIFY(NavigationLink::matches(QUrl(QStringLiteral("https://osmand.net/map/navigate"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map/navigate"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map?end=nan,1"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map?end=0,181"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://fakeosmand.net/map?end=0,0"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net.example.org/map?end=0,0"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/maps?end=0,0"))));
}

void MapViewTest::waitsForLinkedRouteStart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingSwitch(QStringLiteral("short_way"), true);
    const auto car = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map/navigate?end=56.923128,24.169659&via=56.925,24.163"
        "&profile=car&params=avoid_toll")));
    QVERIFY(car);
    planner.beginLinkedRoute(*car, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(56.925, 24.163));
    const auto options = planner.optionsForProfile(QStringLiteral("car"));
    QVERIFY(!options.switches.contains(QStringLiteral("short_way")));
    QVERIFY(options.switches.value(QStringLiteral("avoid_toll")));
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    QCOMPARE(settings.value(QStringLiteral("routing/switches/car/avoid_toll")), QVariant(true));

    const QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), QDateTime::currentDateTimeUtc());
    planner.clear();
    planner.updatePosition(fix);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    planner.beginLinkedRoute(*car, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    planner.setMaps({testMap()});
    planner.updatePosition(fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.stops(), QList<QPointF>({{24.163, 56.925}}));

    const auto walk = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=pedestrian&params=height_obstacles:false")));
    QVERIFY(walk);
    planner.beginLinkedRoute(*walk, fix);
    QVERIFY(planner.stops().isEmpty());
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(planner.optionsForProfile(planner.profile()).switches.value(QStringLiteral("height_obstacles"), true), false);

    const auto unknown = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=unknown&params=height_obstacles")));
    QVERIFY(unknown);
    planner.beginLinkedRoute(*unknown, {});
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(planner.optionsForProfile(planner.profile()).switches.value(QStringLiteral("height_obstacles"), true), false);
    planner.choosePoint({24.159547, 56.92607});
    QVERIFY(planner.state() != RoutePlanner::PickStart);

    const auto bike = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=bicycle"
        "&params=driving_style_balance:false,driving_style_safety,width=1.5")));
    QVERIFY(bike);
    planner.beginLinkedRoute(*bike, {});
    const auto bikeOptions = planner.optionsForProfile(planner.profile());
    QCOMPARE(bikeOptions.switches.value(QStringLiteral("driving_style_balance"), true), false);
    QVERIFY(bikeOptions.switches.value(QStringLiteral("driving_style_safety")));
    QCOMPARE(bikeOptions.dimensions.value(QStringLiteral("width")), 1.5);
    planner.setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    QVERIFY(planner.optionsForProfile(planner.profile()).switches.isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/driving_style_balance")));
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/driving_style_safety")));
}

void MapViewTest::opensNavigationLinkOnPhone()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QVERIFY(map->mapsLoading());
    const QUrl url(QStringLiteral("https://osmand.net/map/navigate?start=56.92607,24.159547"
                                  "&end=56.923128,24.169659&via=56.925,24.163&profile=car"));
    const QVariantMap target{{QStringLiteral("navigationUrl"), url}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target))));
    QTRY_VERIFY(!map->mapsLoading());
    auto *planner = map->routePlanner();
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->stops(), QList<QPointF>({{24.163, 56.925}}));
    QVERIFY(!planner->points().isEmpty());
    auto *directions = sceneItem(window->contentItem(), QStringLiteral("routeDirections"));
    QTRY_VERIFY(directions && directions->isVisible());
    waitForLayers(window);
    QTRY_VERIFY_WITH_TIMEOUT(showsRoute(window->grabWindow()), 15000);
    saveScreenshot(window, QStringLiteral("phone-navigation-link.png"));

    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(directions);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
}

void MapViewTest::opensCoordinateResultWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    const auto geoPoint = map->search()->coordinateLocation(QStringLiteral("geo:0,0?q=56.95,24.1(Test)"));
    QVERIFY(geoPoint.isValid());
    QCOMPARE(geoPoint.toPointF(), QPointF(24.1, 56.95));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("geo:0,0?q=Riga")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("geo:0,0;u=bad")).isValid());
    const auto pasted = map->search()->coordinateLocation(QStringLiteral("A place\r\ngeo:0,0?q=56.95,24.1(Test)\nhttps://osmand.net/map"));
    QVERIFY(pasted.isValid());
    QCOMPARE(pasted.toPointF(), QPointF(24.1, 56.95));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("A place\ngeo:0,0?q=Riga")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("A place\n56.95,24.1")).isValid());
    const auto mapLink = map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?pin=56.95,24.1#16/56.95/24.1"));
    QVERIFY(mapLink.isValid());
    QCOMPARE(mapLink.toPointF(), QPointF(24.1, 56.95));
    const auto sharedMap = map->search()->coordinateLocation(QStringLiteral("Place\nhttps://osmand.net/map?pin=56.95,24.1#16/56.95/24.1"));
    QVERIFY(sharedMap.isValid());
    QCOMPARE(sharedMap.toPointF(), QPointF(24.1, 56.95));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://evil-osmand.net/map?pin=56.95,24.1")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?pin=91,24")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?pin=56,24&pin=1,2")).isValid());
    const auto latLonLink = map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&pin=1,2"));
    QVERIFY(latLonLink.isValid());
    QCOMPARE(latLonLink.toPointF(), QPointF(24.1, 56.95));
    const auto pastedLatLon = map->search()->coordinateLocation(QStringLiteral("Place\nhttps://osmand.net/map?lat=56.95&lon=24.1"));
    QVERIFY(pastedLatLon.isValid());
    QCOMPARE(pastedLatLon.toPointF(), QPointF(24.1, 56.95));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?lat=56&lat=57&lon=24")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?lat=91&lon=24&pin=1,2")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://osmand.net/map?lat=56&pin=1,2")).isValid());
    const auto osmLink = map->search()->coordinateLocation(QStringLiteral("https://www.openstreetmap.org/#map=16/56.95/24.1"));
    QVERIFY(osmLink.isValid());
    QCOMPARE(osmLink.toPointF(), QPointF(24.1, 56.95));
    const auto markedOsm = map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=16/56.95/24.1"));
    QVERIFY(markedOsm.isValid());
    QCOMPARE(markedOsm.toPointF(), QPointF(24.2, 56.96));
    const auto markerOnly = map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2"));
    QVERIFY(markerOnly.isValid());
    QCOMPARE(markerOnly.toPointF(), QPointF(24.2, 56.96));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/?mlat=91&mlon=24")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/?mlat=56&mlon=24&mlon=25")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/?mlat=56.96#map=16/56.95/24.1")).isValid());
    const auto pastedOsm = map->search()->coordinateLocation(QStringLiteral("Place\nhttps://openstreetmap.org/#map=16/56.95/24.1"));
    QVERIFY(pastedOsm.isValid());
    QCOMPARE(pastedOsm.toPointF(), QPointF(24.1, 56.95));
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://evil-openstreetmap.org/#map=16/56.95/24.1")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://attacker@openstreetmap.org/#map=16/56.95/24.1")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/#map=16/91/24")).isValid());
    QVERIFY(!map->search()->coordinateLocation(QStringLiteral("https://openstreetmap.org/#map=bad/56/24")).isValid());
    const auto zoomFor = [map](const QString &text) {
        return map->search()->coordinateMapTarget(text).value(QStringLiteral("zoom"), -1).toInt();
    };
    QCOMPARE(zoomFor(QStringLiteral("geo:56.95,24.1?z=12.8")), 12);
    QCOMPARE(zoomFor(QStringLiteral("geo:56.95,24.1?z=0")), 1);
    QCOMPARE(zoomFor(QStringLiteral("geo:56.95,24.1?z=0.9")), 1);
    QCOMPARE(zoomFor(QStringLiteral("geo:56.95,24.1?z=12&z=13")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&z=12&zoom=13")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&z=12&z=13")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&from=1,2&z=14")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&zoom=13")), 13);
    QCOMPARE(zoomFor(QStringLiteral("Place\nhttps://osmand.net/map?pin=56.95,24.1#14/56.95/24.1")), 14);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?pin=56.95,24.1#14")), 14);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?pin=56.95,24.1#32")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://osmand.net/map?pin=56.95,24.1#14/91/23")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=15/56.95/24.1")), 15);
    QCOMPARE(zoomFor(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=bad/56.95/24.1")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=15/91/24.1")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2&route=1,2;3,4#map=15/56.95/24.1")), 0);
    QCOMPARE(zoomFor(QStringLiteral("https://openstreetmap.org/#map=bad/56.95/24.1")), -1);
    QCOMPARE(zoomFor(QStringLiteral("https://osm.org/go/0EEQjE")), 10);
    QCOMPARE(zoomFor(QStringLiteral("https://osm.org/go/0EEQjE-")), 8);
    QCOMPARE(zoomFor(QStringLiteral("https://osm.org/go/0EEQjE--")), 9);
    QCOMPARE(zoomFor(QStringLiteral("https://osm.org/go/A")), 1);
    QCOMPARE(zoomFor(QStringLiteral("56.95,24.1")), 0);
    const QList<QPair<QString, int>> linkZoomCases{
        {QStringLiteral("https://openstreetmap.org/#map=12.8/56/24"), 12},
        {QStringLiteral("https://openstreetmap.org/?mlat=56&mlon=24#map=9/91/23"), 0},
        {QStringLiteral("https://openstreetmap.org/?mlat=56&mlon=24&route=1,2;3,4#map=9/55/23"), 0},
        {QStringLiteral("https://osmand.net/map?pin=56,24&z=14#10/55/23"), 10},
        // Android takes pin zoom only from the fragment, never from z.
        {QStringLiteral("https://osmand.net/map?pin=56,24&z=14"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24#10/55/23"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&from=1,2&z=14"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&z=12&z=13"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&z=12&zoom=13"), 0},
        {QStringLiteral("https://osmand.net/map?pin=56,24#14/91/23"), 0},
        {QStringLiteral("geo:56,24?z=11&z=bad"), 0},
        {QStringLiteral("Place\nhttps://osm.org/go/ABCDE\ngeo:1,2?z=12"), 7},
        {QStringLiteral("Place\ngeo:1,2?z=12\nhttps://openstreetmap.org/#map=9/55/23"), 12}
    };
    for (const auto &[link, zoom] : linkZoomCases) {
        QVERIFY2(map->search()->coordinateLocation(link).isValid(), qPrintable(link));
        QCOMPARE(zoomFor(link), zoom);
        map->search()->setQuery(link);
        QTRY_COMPARE(map->search()->rowCount(), 1);
        QCOMPARE(map->search()->resultPreferredZoom(0), zoom);
    }
    const auto coarse = map->search()->coordinateLocation(QStringLiteral("849V0000+"));
    QVERIFY(coarse.isValid());
    QCOMPARE(coarse.toPointF(), QPointF(-122.5, 37.5));
    const auto coarser = map->search()->coordinateLocation(QStringLiteral("84000000+"));
    QVERIFY(coarser.isValid());
    QCOMPARE(coarser.toPointF(), QPointF(-130.0, 40.0));
    QVERIFY(!CoordinateFormats::parseGrid(QStringLiteral("849V0000+22")));
    QVERIFY(!CoordinateFormats::parseGrid(QStringLiteral("849V0020+")));
    const auto eightDigits = CoordinateFormats::parseGrid(QStringLiteral("849VCWC8+"));
    QVERIFY(eightDigits);
    QVERIFY(QLineF(*eightDigits, QPointF(-122.08375, 37.42125)).length() < 0.000001);
    QVERIFY(!CoordinateFormats::parseGrid(QStringLiteral("849VCWC8+R")));
    const auto shortEight = CoordinateFormats::recoverShortPlusCode(QStringLiteral("CWC8+"),
                                                                    QPointF(-122.084, 37.422));
    QVERIFY(shortEight);
    QVERIFY(QLineF(*shortEight, *eightDigits).length() < 0.000001);
    QVERIFY(!CoordinateFormats::recoverShortPlusCode(QStringLiteral("+"), QPointF(-122.084, 37.422)));
    QVERIFY(!CoordinateFormats::recoverShortPlusCode(QStringLiteral("CWC8+R"), QPointF(-122.084, 37.422)));
    const QPointF reference(24.1, 56.95);
    map->search()->setCenter(reference);
    const auto fullCode = CoordinateFormats::format(QStringLiteral("builtin:olc"), reference);
    const auto expectedCodeLocation = map->search()->coordinateLocation(fullCode).toPointF();
    const auto shortCode = fullCode.mid(4);
    const auto recovered = map->search()->coordinateLocation(shortCode);
    QVERIFY(recovered.isValid());
    QVERIFY(QLineF(recovered.toPointF(), expectedCodeLocation).length() < 0.000001);
    map->search()->setQuery(shortCode);
    QCOMPARE(map->search()->rowCount(), 1);
    const auto locationRole = map->search()->roleNames().key("placeLocation");
    QVERIFY(QLineF(map->search()->data(map->search()->index(0), locationRole).toPointF(),
                   expectedCodeLocation).length() < 0.000001);
    QVERIFY(!map->search()->canSearchMore());
    const QPointF distantReference(-122.084, 37.422);
    map->search()->setCenter(distantReference);
    const auto distantResult = CoordinateFormats::recoverShortPlusCode(shortCode, distantReference);
    QVERIFY(distantResult);
    QVERIFY(QLineF(map->search()->data(map->search()->index(0), locationRole).toPointF(),
                   *distantResult).length() < 0.000001);
    QVERIFY(QLineF(*distantResult, expectedCodeLocation).length() > 1);
    map->search()->setCenter(reference);
    map->search()->setQuery(QString());
    QVERIFY(!CoordinateFormats::recoverShortPlusCode(QStringLiteral("ABC+DE"), reference));
    const QPointF acrossBoundary(24.0999, 56.9499);
    const QPointF adjacent(24.1001, 56.9501);
    const auto adjacentFull = CoordinateFormats::format(QStringLiteral("builtin:olc"), adjacent);
    const auto shifted = CoordinateFormats::recoverShortPlusCode(adjacentFull.mid(4), acrossBoundary);
    QVERIFY(shifted);
    const auto decodedAdjacent = CoordinateFormats::parseGrid(adjacentFull);
    QVERIFY(decodedAdjacent);
    QVERIFY(QLineF(*shifted, *decodedAdjacent).length() < 0.000001);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);

    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(query);
    auto *accessibleQuery = QAccessible::queryAccessibleInterface(query);
    QVERIFY(accessibleQuery);
    QCOMPARE(accessibleQuery->role(), QAccessible::EditableText);
    QCOMPARE(accessibleQuery->text(QAccessible::Name),
             QStringLiteral("Find a place or enter coordinates"));
    auto *touch = QTest::createTouchDevice();
    const auto queryPosition = sceneCenter(query);
    QTest::touchEvent(window, touch).press(0, queryPosition, window);
    QTest::touchEvent(window, touch).release(0, queryPosition, window);
    QTRY_VERIFY(query->hasActiveFocus());
    for (const auto key : {Qt::Key_5, Qt::Key_6, Qt::Key_Period, Qt::Key_9, Qt::Key_5, Qt::Key_Comma,
                           Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchResult")); };
    QTRY_VERIFY(row() && row()->isVisible());
    QCOMPARE(row()->property("placeDetail").toString(), QStringLiteral("Coordinates"));
    auto *resultAccessible = QAccessible::queryAccessibleInterface(row());
    QVERIFY(resultAccessible);
    QVERIFY(resultAccessible->actionInterface());
    QVERIFY(resultAccessible->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
    QCOMPARE(resultAccessible->text(QAccessible::Name), row()->property("placeTitle").toString());
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(row()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(query->hasActiveFocus());
    saveScreenshot(window, QStringLiteral("phone-coordinate-search.png"));
    resultAccessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    const QPointF expected(24.1, 56.95);
    QTRY_VERIFY(QLineF(map->center(), expected).length() < 0.00001);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("56.950000, 24.100000"));
    auto *zoomPanel = sceneItem(window->contentItem(), QStringLiteral("mapZoomPanel"));
    QVERIFY(zoomPanel);
    auto *zoomIn = sceneItem(window->contentItem(), QStringLiteral("mapZoomIn"));
    auto *zoomOut = sceneItem(window->contentItem(), QStringLiteral("mapZoomOut"));
    auto *tilt = sceneItem(window->contentItem(), QStringLiteral("mapTilt"));
    QVERIFY(zoomIn && zoomIn->isVisible());
    QVERIFY(zoomOut && zoomOut->isVisible());
QVERIFY(tilt && !tilt->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("compactMapTopActions"))->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("mapCompass"))->isVisible());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
    QVERIFY(zoomPanel->mapToScene(QPointF(0, zoomPanel->height())).y()
            <= panel->mapToScene(QPointF()).y());
    saveScreenshot(window, QStringLiteral("phone-place-hud.png"));

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(query);
    const auto pastePosition = sceneCenter(query);
    QTest::touchEvent(window, touch).press(0, pastePosition, window);
    QTest::touchEvent(window, touch).release(0, pastePosition, window);
    QTRY_VERIFY(query->hasActiveFocus());
    QGuiApplication::clipboard()->setText(
        QStringLiteral("https://www.openstreetmap.org/search?query=56.975%2C24.105"));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
    const QPointF searchLinkLocation(24.105, 56.975);
    QTRY_VERIFY(row() && row()->isVisible()
                && row()->property("placeLocation").toPointF() == searchLinkLocation);
    const auto searchLinkPosition = sceneCenter(row());
    QTest::touchEvent(window, touch).press(0, searchLinkPosition, window);
    QTest::touchEvent(window, touch).release(0, searchLinkPosition, window);
    QTRY_VERIFY(QLineF(map->center(), searchLinkLocation).length() < 0.00001);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("56.975000, 24.105000"));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-osm-search-link-result.png"));
    panel->setHeight(panel->parentItem()->height() - 10);
    QTRY_VERIFY(zoomPanel->isVisible());
    QTRY_VERIFY(zoomPanel->mapToScene(QPointF()).y() >= 0);

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(query);
    query->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const auto key : {Qt::Key_5, Qt::Key_6, Qt::Key_Period, Qt::Key_9, Qt::Key_6, Qt::Key_Comma,
                           Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    QTRY_VERIFY(row() && row()->property("placeLocation").toPointF() == QPointF(24.1, 56.96));
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(row()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, 56.96)).length() < 0.00001);

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    map->search()->setQuery(QStringLiteral("https://www.openstreetmap.org/#map=12/56.97/24.1"));
    QTRY_VERIFY(row() && row()->isVisible()
                && row()->property("placeLocation").toPointF() == QPointF(24.1, 56.97));
    const auto touchPosition = sceneCenter(row());
    QTest::touchEvent(window, touch).press(0, touchPosition, window);
    QTest::touchEvent(window, touch).release(0, touchPosition, window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, 56.97)).length() < 0.00001);
    QTRY_COMPARE(map->zoom(), 12.0f);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("56.970000, 24.100000"));
    saveScreenshot(window, QStringLiteral("phone-coordinate-link-result.png"));

    const auto plusPoint = CoordinateFormats::parseGrid(QStringLiteral("849VCWC8+R9CFGHJ"));
    QVERIFY(plusPoint);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    map->search()->setQuery(QStringLiteral("849VCWC8+R9CFGHJWX"));
    QTRY_VERIFY(row() && row()->isVisible()
                && QLineF(row()->property("placeLocation").toPointF(), *plusPoint).length() < 0.000001);
    saveScreenshot(window, QStringLiteral("phone-extended-plus-code-search.png"));
    const auto plusPosition = sceneCenter(row());
    QTest::touchEvent(window, touch).press(0, plusPosition, window);
    QTest::touchEvent(window, touch).release(0, plusPosition, window);
    QTRY_VERIFY(QLineF(map->center(), *plusPoint).length() < 0.00001);
    QTRY_VERIFY(panel->isVisible());

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch, item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("placeQuery"));
    map->search()->setQuery({});
    QTRY_VERIFY(item("searchEverywhere") && item("searchEverywhere")->isVisible());
    waitForLayers(window);
    tap("searchEverywhere");
    QTRY_VERIFY(item("advancedCoordinateSearch") && item("advancedCoordinateSearch")->isVisible());
    tap("advancedCoordinateSearch");
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("geo:56.98,24.1?z=13")));
    tap("showCoordinateSearch");
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, 56.98)).length() < 0.00001);
    QTRY_COMPARE(map->zoom(), 13.0f);
    saveScreenshot(window, QStringLiteral("phone-coordinate-dialog-link-result.png"));
}

void MapViewTest::completesPartialCoordinateWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setCoordinateFormatIds({QStringLiteral("epsg:3857")});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto *const completionName = "completeCoordinateSearch";
    const auto offersCompletion = [&] { return item(completionName) && item(completionName)->isVisible(); };

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    // Each edit must dismiss a visible offer, even when it completes a valid pair.
    for (const auto &[partial, text] : {std::pair{"56", "56 Riga"}, {"90", "90.1"},
                                       {"56.95", "56.95,24.1"}, {"S 12", "S -12"},
                                       {"12", "12 Main Street"}, {"12", "12 N"},
                                       {"0.5", ".5"}, {"12", "https://example.org/12"},
                                       {"12.5", "12.5.6"}, {"12.5", "12-3"}, {"12.5", "Riga"}}) {
        map->search()->setQuery(QString::fromLatin1(partial));
        QTRY_VERIFY(offersCompletion());
        map->search()->setQuery(QString::fromLatin1(text));
        QVERIFY2(!offersCompletion(), text);
        map->search()->setQuery(QString::fromLatin1(partial));
        QTRY_VERIFY2(offersCompletion(), partial);
    }
    // An overflowing numeric token must not become a coordinate completion.
    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(offersCompletion());
    map->search()->setQuery(QStringLiteral("9").repeated(400));
    QTRY_VERIFY(!offersCompletion());

    // At the pole the completion is valid, but a value just beyond it and
    // a signed hemisphere token are rejected rather than silently rewritten.
    map->search()->setQuery(QStringLiteral("S 90"));
    QTRY_VERIFY(offersCompletion());
    QCOMPARE(item(completionName)->property("text").toString(),
             QStringLiteral("Complete coordinates: -90"));
    map->search()->setQuery(QStringLiteral("S 90.01"));
    QTRY_VERIFY(!offersCompletion());
    map->search()->setQuery(QStringLiteral("S-12.5"));
    QTRY_VERIFY(!offersCompletion());
    map->search()->setQuery(QStringLiteral("S 12.5"));
    QTRY_VERIFY(offersCompletion());
    QCOMPARE(item(completionName)->property("text").toString(),
             QStringLiteral("Complete coordinates: -12.5"));

    map->search()->setQuery(QStringLiteral("ordinary place"));
    QTRY_VERIFY(item("advancedCoordinateSearch") && item("advancedCoordinateSearch")->isVisible());
    tap(item("advancedCoordinateSearch"));
    auto *ordinaryDialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(ordinaryDialog);
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QString());
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    // Android's partial-location parser accepts zero as a latitude.
    map->search()->setQuery(QStringLiteral("0"));
    QTRY_VERIFY(offersCompletion());
    QCOMPARE(item(completionName)->property("text").toString(),
             QStringLiteral("Complete coordinates: 0"));
    tap(item(completionName));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("0, "));
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    // The donor's negative latitude also enters through the completion offer.
    map->search()->setQuery(QStringLiteral("  -12.5,  "));
    QTRY_VERIFY(offersCompletion());
    QCOMPARE(item(completionName)->property("text").toString(),
             QStringLiteral("Complete coordinates: -12.5"));
    tap(item(completionName));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, "));
    QCOMPARE(item("coordinateSearchFirst")->property("cursorPosition").toInt(), 7);
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    // The ordinary Coordinates action also carries a partial latitude forward.
    map->search()->setQuery(QStringLiteral("  -12.5,  "));
    QTRY_VERIFY(offersCompletion());
    tap(item("advancedCoordinateSearch"));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, "));
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    // A northern hemisphere prefix is normalized in the offer and dialog.
    map->search()->setQuery(QStringLiteral("N12.5"));
    QTRY_VERIFY(offersCompletion());
    QCOMPARE(item(completionName)->property("text").toString(),
             QStringLiteral("Complete coordinates: 12.5"));
    tap(item(completionName));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QCOMPARE(ordinaryDialog->property("formatId").toString(), QStringLiteral("builtin:ddd"));
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("12.5, "));
    tap(item("showCoordinateSearch"));
    QTRY_VERIFY(item("coordinateSearchError") && item("coordinateSearchError")->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(item("coordinateSearchError"));
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name),
             item("coordinateSearchError")->property("text").toString());
    QVERIFY(!accessibleError->text(QAccessible::Name).isEmpty());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(offersCompletion());
    tap(item(completionName));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("12.5, "));
    QCOMPARE(ordinaryDialog->property("message").toString(), QString());
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(offersCompletion());
    map->search()->setQuery(QString());
    QTRY_VERIFY(item("searchAddress") && item("searchAddress")->isVisible());
    tap(item("searchAddress"));
    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(!offersCompletion());
    map->search()->setQuery(QString());
    QTRY_VERIFY(item("searchEverywhere") && item("searchEverywhere")->isVisible());
    tap(item("searchEverywhere"));
    auto *query = item("placeQuery");
    QVERIFY(query);
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const auto key : {Qt::Key_S, Qt::Key_Space, Qt::Key_1, Qt::Key_2, Qt::Key_Period, Qt::Key_5})
        QTest::keyClick(window, key);
    QTRY_VERIFY(offersCompletion());
    QVERIFY(item(completionName)->property("text").toString().contains(QStringLiteral("-12.5")));
    saveScreenshot(window, QStringLiteral("phone-partial-coordinate-offer.png"));

    tap(item(completionName));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(dialog->property("formatId").toString(), QStringLiteral("builtin:ddd"));
    auto *input = item("coordinateSearchFirst");
    QVERIFY(input);
    QTRY_VERIFY(input->hasActiveFocus());
    QCOMPARE(input->property("text").toString(), QStringLiteral("-12.5, "));
    QCOMPARE(input->property("cursorPosition").toInt(), 7);
    saveScreenshot(window, QStringLiteral("phone-partial-coordinate-prefill.png"));
    tap(item("showCoordinateSearch"));
    QTRY_VERIFY(item("coordinateSearchError") && item("coordinateSearchError")->isVisible());
    tap(input);
    QTRY_VERIFY(input->hasActiveFocus());
    QString edited = input->property("text").toString();
    edited.insert(input->property("cursorPosition").toInt(), QLatin1Char('2'));
    QTest::keyClick(window, Qt::Key_2);
    QTRY_COMPARE(input->property("text").toString(), edited);
    QTRY_VERIFY(!item("coordinateSearchError")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QCOMPARE(map->search()->query(), QStringLiteral("s 12.5"));
    QTRY_VERIFY(offersCompletion());

    map->search()->setQuery(QStringLiteral("56.95,"));
    QTRY_VERIFY(offersCompletion());
    tap(item(completionName));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("56.95, "));
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    tap(item("showCoordinateSearch"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, 56.95)).length() < 0.00001);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
}

void MapViewTest::completesSouthernPartialCoordinateWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setCoordinateFormatIds({QStringLiteral("epsg:3857")});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    map->search()->setQuery(QStringLiteral("S 12.5"));
    QTRY_VERIFY(item("completeCoordinateSearch") && item("completeCoordinateSearch")->isVisible());
    QCOMPARE(item("completeCoordinateSearch")->property("text").toString(),
             QStringLiteral("Complete coordinates: -12.5"));
    tap(item("completeCoordinateSearch"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(dialog->property("formatId").toString(), QStringLiteral("builtin:ddd"));
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, "));
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, 24.1"));
    tap(item("showCoordinateSearch"));
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, -12.5)).length() < 0.00001);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
}

void MapViewTest::searchesFavoritesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF location(24.15, 56.93);
    QVERIFY(favorites.addFavorite(QStringLiteral("River walk"), QStringLiteral("Travel"), location,
                                  QStringLiteral("Riverside"), QStringLiteral("12 River Road"), {}));
    QVERIFY(favorites.add(QStringLiteral("Hidden river"), QStringLiteral("Hidden"), location));
    QVERIFY(favorites.editGroup(QStringLiteral("Hidden"), QStringLiteral("Hidden"),
                               QStringLiteral("#123abc"), false, false));
    for (int index = 0; index < 5; ++index)
        QVERIFY(favorites.add(QStringLiteral("Camp %1").arg(index), QStringLiteral("Outdoors"), location));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QVERIFY(map->openedMaps().isEmpty());
    auto *search = map->search();
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && action->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, item](const char *name) {
        auto *target = item(name);
        QVERIFY(target && target->isVisible());
        const auto position = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto type = [window, item, tap](const QString &text) {
        tap("placeQuery");
        QTRY_VERIFY(item("placeQuery")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const auto letter : text)
            QTest::keyClick(window, letter.toLatin1());
    };
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto title = [search, titleRole] { return search->data(search->index(0), titleRole).toString(); };

    type(QStringLiteral("river"));
    const auto hasRiverFavorite = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            if (search->data(search->index(row), titleRole).toString() == QStringLiteral("River walk"))
                return true;
        }
        return false;
    };
    QTRY_VERIFY(hasRiverFavorite());
    type(QStringLiteral("travel"));
    QTRY_COMPARE(search->query(), QStringLiteral("travel"));
    QTRY_VERIFY(hasRiverFavorite());
    type(QStringLiteral("outdoors"));
    QTRY_COMPARE(title(), QStringLiteral("Outdoors"));
    QTRY_VERIFY(item("searchResult") && item("searchResult")->property("canEnterGroup").toBool());
    tap("searchResult");
    QTRY_COMPARE(search->favoriteScope(), QStringLiteral("Outdoors"));
    QTRY_COMPARE(search->rowCount(), 5);
    saveScreenshot(window, QStringLiteral("phone-favorite-search.png"));
    tap("backFavoriteScope");
    QTRY_VERIFY(search->favoriteScope().isEmpty());
    QCOMPARE(search->query(), QStringLiteral("outdoors"));
    type(QStringLiteral("travel"));
    const auto riverRow = [&] {
        for (int row = 0; row < search->rowCount(); ++row)
            if (search->data(search->index(row), titleRole).toString() == u"River walk")
                return row;
        return -1;
    };
    QTRY_VERIFY(riverRow() >= 0);
    auto *results = item("searchResults");
    QVERIFY(results);
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, riverRow()), Q_ARG(int, 2)));
    QQuickItem *riverItem = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, riverItem),
                                          Q_ARG(int, riverRow())) && riverItem && riverItem->isVisible());
    const auto riverPosition = sceneCenter(riverItem);
    QTest::touchEvent(window, touch).press(0, riverPosition, window);
    QTest::touchEvent(window, touch).release(0, riverPosition, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QCOMPARE(item("placeName")->property("text").toString(), QStringLiteral("River walk"));
    QVERIFY(item("placePanel")->property("saved").toBool());
    QCOMPARE(item("placePanel")->property("placeAddress").toString(), QStringLiteral("12 River Road"));
    QVERIFY(item("favoritePlace") && !item("favoritePlace")->isEnabled());
    waitForLayers(window);
    revealControl(item("sharePlace"));
    QVERIFY(!window->grabWindow().isNull());
    tap("sharePlace");
    auto *shareDialog = window->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QTRY_VERIFY(shareDialog && shareDialog->property("opened").toBool());
    tap("copyPlaceAddress");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("12 River Road"));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    search->setQuery(QStringLiteral("river"));
    QTRY_VERIFY(hasRiverFavorite());
    QVERIFY(favorites.remove(0));
    QTRY_VERIFY(!hasRiverFavorite());
}

void MapViewTest::showsPoiNamesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(file.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(2.2945, 48.8584), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    auto *search = map->search();
    search->setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY(!search->busy());
    int tower = -1;
    for (int row = 0; row < search->rowCount(); ++row) {
        const auto names = search->osmPoi(row).value(QStringLiteral("names")).toMap();
        if (names.value(QString()).toString() == QLatin1String("Tour Eiffel")
            && names.value(QStringLiteral("en")).toString() == QLatin1String("Eiffel Tower")) {
            tower = row;
            break;
        }
    }
    QVERIFY(tower >= 0);
    auto *list = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(list);
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, tower), Q_ARG(int, 2)));
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, tower)) && result && result->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        QVERIFY(item && item->isVisible());
        revealControl(item);
        QTest::qWait(100);
        const auto bounds = item->mapRectToScene(item->boundingRect());
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds));
        for (auto *parent = item->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip())
                QVERIFY(parent->mapRectToScene(parent->boundingRect()).contains(bounds));
        }
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(result);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTRY_VERIFY(item("poiNames") && item("poiNames")->isVisible());
    waitForLayers(window);
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-poi-names-before-tap.png"));
    tap(item("poiNames"));
    QTRY_VERIFY(item("poiNames")->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-poi-names-after-tap.png"));
    QTRY_VERIFY(item("poiName-en") && item("poiName-en")->isVisible());
    QCOMPARE(item("poiName-en")->property("text").toString(), QStringLiteral("en: Eiffel Tower"));
    revealControl(item("poiName-en"));
    saveScreenshot(window, QStringLiteral("phone-poi-names.png"));
    QGuiApplication::clipboard()->clear();
    auto point = sceneCenter(item("poiName-en"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("en: Eiffel Tower"));
    QTest::touchEvent(window, touch).release(0, point, window);
    QVERIFY(item("poiNames")->property("checked").toBool());
    auto *copyName = item("copyPoiName-en");
    QTRY_VERIFY(copyName && copyName->isVisible());
    revealControl(copyName);
    QGuiApplication::clipboard()->clear();
    copyName->forceActiveFocus();
    QTRY_VERIFY(copyName->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("en: Eiffel Tower"));
    const auto *namesAccessible = QAccessible::queryAccessibleInterface(item("poiNames"));
    QVERIFY(namesAccessible);
    QCOMPARE(namesAccessible->role(), QAccessible::Button);
    QVERIFY(namesAccessible->text(QAccessible::Name).startsWith(QStringLiteral("Names")));
    item("poiNames")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!item("poiNames")->property("checked").toBool());
    QTRY_VERIFY(item("poiAlternateNames") && item("poiAlternateNames")->isVisible());
    tap(item("poiAlternateNames"));
    QTRY_VERIFY(item("poiAlternateName-sr") && item("poiAlternateName-sr")->isVisible());
    QCOMPARE(item("poiAlternateName-sr")->property("text").toString(), QString::fromUtf8("sr: Ајфелов торањ"));
    revealControl(item("poiAlternateName-sr"));
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-poi-alternate-names.png"));
    QGuiApplication::clipboard()->clear();
    point = sceneCenter(item("poiAlternateName-sr"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString::fromUtf8("sr: Ајфелов торањ"));
    QTest::touchEvent(window, touch).release(0, point, window);
    QVERIFY(item("poiAlternateNames")->property("checked").toBool());
    auto *copyAlternate = item("copyPoiAlternateName-sr");
    QTRY_VERIFY(copyAlternate && copyAlternate->isVisible());
    revealControl(copyAlternate);
    QGuiApplication::clipboard()->clear();
    copyAlternate->forceActiveFocus();
    QTRY_VERIFY(copyAlternate->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString::fromUtf8("sr: Ајфелов торањ"));
    const auto *alternateAccessible = QAccessible::queryAccessibleInterface(item("poiAlternateNames"));
    QVERIFY(alternateAccessible);
    QCOMPARE(alternateAccessible->role(), QAccessible::Button);
    QVERIFY(alternateAccessible->text(QAccessible::Name).startsWith(QStringLiteral("Alternate names")));
    item("poiAlternateNames")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!item("poiAlternateNames")->property("checked").toBool());
}

void MapViewTest::searchesPoiCategoriesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF center(13.73815, 51.04933);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, center, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
    auto *search = map->search();
    QVERIFY(search->categories().size() > 5);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("searchCategories"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategory-sustenance")));
    saveScreenshot(window, QStringLiteral("phone-search-categories.png"));
    tap(QStringLiteral("searchCategory-sustenance"));
    QTRY_COMPARE(search->category(), QStringLiteral("sustenance"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto hasBeerGarden = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            if (search->data(search->index(row), titleRole).toString().contains(QStringLiteral("Biergarten")))
                return true;
        }
        return false;
    };
    QVERIFY(hasBeerGarden());
    search->setCategory(QStringLiteral("shop"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(!hasBeerGarden());
    search->setCategory(QStringLiteral("sustenance"));
    search->setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(hasBeerGarden());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    saveScreenshot(window, QStringLiteral("phone-search-category-results.png"));
    int hoursRow = -1;
    QString schedule;
    for (int row = 0; row < search->rowCount(); ++row) {
        schedule = search->osmPoi(row).value(QStringLiteral("openingHours")).toString();
        if (!schedule.isEmpty()) {
            hoursRow = row;
            break;
        }
    }
    QVERIFY2(hoursRow >= 0, "The Biergarten results should include a POI with opening hours");
    QCOMPARE(search->historyPoiMetadata(hoursRow).value(QStringLiteral("openingHours")).toString(), schedule);
    const QTemporaryDir historyDir;
    QVERIFY(historyDir.isValid());
    SearchHistory hoursHistory(historyDir.filePath(QStringLiteral("history.json")));
    QVERIFY(hoursHistory.recordPoi(QStringLiteral("Hours POI"), {}, QPointF(13.0, 51.0),
                                   search->historyPoiMetadata(hoursRow)));
    SearchHistory reloadedHours(historyDir.filePath(QStringLiteral("history.json")));
    QCOMPARE(reloadedHours.backupEntries().first().toObject().value(QStringLiteral("openingHours")).toString(), schedule);
    QVERIFY(reloadedHours.recordPoi(QStringLiteral("Hours POI"), {}, QPointF(13.0, 51.0), {}));
    QCOMPARE(reloadedHours.backupEntries().first().toObject().value(QStringLiteral("openingHours")).toString(), schedule);
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, hoursRow), Q_ARG(int, 2)));
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, hoursRow)) && result && result->isVisible());
    const auto position = sceneCenter(result);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item(QStringLiteral("placePanel")) && item(QStringLiteral("placePanel"))->isVisible());
    const auto hours = [&] { return item(QStringLiteral("poiOpeningHours")); };
    QTRY_VERIFY(hours() && hours()->isVisible());
    waitForLayers(window);
    QTest::qWait(500);
    const auto hoursText = hours()->property("text").toString();
    QVERIFY(hoursText.endsWith(schedule));
    QVERIFY(hoursText.startsWith(QStringLiteral("Open now\n"))
            || hoursText.startsWith(QStringLiteral("Closed now\n")));
    saveScreenshot(window, QStringLiteral("phone-search-poi-opening-hours.png"));
    revealControl(hours());
    QGuiApplication::clipboard()->clear();
    const auto hoursPosition = sceneCenter(hours());
    QTest::touchEvent(window, touch).press(0, hoursPosition, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), hoursText);
    QTest::touchEvent(window, touch).release(0, hoursPosition, window);
    auto *copyHours = item(QStringLiteral("copyPoiOpeningHours"));
    QVERIFY(copyHours && copyHours->isVisible());
    const auto *copyAccessible = QAccessible::queryAccessibleInterface(copyHours);
    QVERIFY(copyAccessible);
    QCOMPARE(copyAccessible->role(), QAccessible::Button);
    QCOMPARE(copyAccessible->text(QAccessible::Name), QStringLiteral("Copy opening hours"));
    QGuiApplication::clipboard()->clear();
    copyHours->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), hoursText);

    auto *panel = item(QStringLiteral("placePanel"));
    QVERIFY(panel->setProperty("osmPoi", QVariantMap{{QStringLiteral("openingHours"), QStringLiteral("unknown")}}));
    QTRY_COMPARE(hours()->property("text").toString(), QStringLiteral("Opening hours: unknown"));
    revealControl(hours());
    QGuiApplication::clipboard()->clear();
    const auto unknownPosition = sceneCenter(hours());
    QTest::touchEvent(window, touch).press(0, unknownPosition, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Opening hours: unknown"));
    QTest::touchEvent(window, touch).release(0, unknownPosition, window);
    QVERIFY(panel->setProperty("osmPoi", QVariantMap{}));
    QTRY_VERIFY(!hours()->isVisible());
    QVERIFY(!copyHours->isVisible());
}

void MapViewTest::reopensRealPoiHistoryWithLocale()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(eiffel.toLocalFile()));
    MapSearch search;
    search.setCenter(QPointF(2.2945, 48.8584));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 10000);
    int tower = -1;
    for (int row = 0; row < search.rowCount(); ++row) {
        if (search.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QStringLiteral("Tour Eiffel")) {
            tower = row;
            break;
        }
    }
    QVERIFY(tower >= 0);
    const auto metadata = search.historyPoiMetadata(tower);
    QCOMPARE(metadata.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("tourism"));
    QVERIFY(!metadata.value(QStringLiteral("poiSubtypeKey")).toString().isEmpty());
    const auto roles = search.roleNames();
    const auto title = search.data(search.index(tower), roles.key("placeTitle")).toString();
    const auto location = search.data(search.index(tower), roles.key("placeLocation")).toPointF();
    const auto path = directory.filePath(QStringLiteral("history.json"));
    {
        SearchHistory history(path);
        QVERIFY(history.recordPoi(title, {}, location, metadata));
    }
    SearchHistory reopened(path);
    const auto rows = reopened.filteredHistory(nullptr, title);
    QCOMPARE(rows.size(), 1);
    const auto row = rows.first().toMap();
    const auto key = search.historyPoiCategory(
        row.value(QStringLiteral("historyPoiCategoryKey")).toString(),
        row.value(QStringLiteral("historyPoiSubtypeKey")).toString());
    QCOMPARE(key, QStringLiteral("tourism"));
    QCOMPARE(search.historyPoiCategoryTitle(key), QStringLiteral("Tourism"));
    for (const auto &translation : {qMakePair(QStringLiteral("de"), QStringLiteral("Tourismus")),
                                    qMakePair(QStringLiteral("fr"), QStringLiteral("Tourisme"))}) {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral("osmlin_") + translation.first,
                                QCoreApplication::applicationDirPath()));
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto remove = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        QCOMPARE(search.historyPoiCategoryTitle(key), translation.second);
    }
    QCOMPARE(search.historyPoiCategoryTitle(key), QStringLiteral("Tourism"));
}

void MapViewTest::searchesLocalizedPoiCategoriesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::German));
    QCOMPARE(poiTypePhrase(QStringLiteral("parking")), QStringLiteral("Parkplatz"));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, QPointF(13.73815, 51.04933), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    auto *search = map->search();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);

    const auto suggestionRole = search->roleNames().key("categorySuggestion");
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto parkingSuggestion = [&] {
        int result = -1;
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == u"Parking") {
                if (result != -1)
                    return -1;
                result = row;
            }
        }
        return result;
    };
    search->setQuery(QStringLiteral("Parkplatz"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    search->setQuery(QStringLiteral("Parkhaus"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    const int row = parkingSuggestion();
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, row), Q_ARG(int, 2)));
    QQuickItem *suggestion = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, suggestion),
                                          Q_ARG(int, row)) && suggestion && suggestion->isVisible());
    saveScreenshot(window, QStringLiteral("phone-search-localized-poi-category.png"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(suggestion);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(search->category(), QStringLiteral("parking"));
    QCOMPARE(search->query(), QString());
    search->setCategory({});

    QLocale::setDefault(QLocale(QLocale::French));
    search->setQuery(QStringLiteral("stationnement"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    search->setQuery(QStringLiteral("parking"));
    QTRY_VERIFY(parkingSuggestion() >= 0);

    QLocale::setDefault(QLocale(QLocale::German));
    const auto typeQuery = search->poiQuery(QStringLiteral("poi-type:shop/bakery"));
    QVERIFY(typeQuery);
    QCOMPARE(typeQuery->categories.value(QStringLiteral("shop")), QStringList{QStringLiteral("bakery")});
    for (const auto &category : search->categories())
        QVERIFY(category.toMap().value(QStringLiteral("key")).toString() != QStringLiteral("bakery"));
    const auto bakerySuggestion = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == QStringLiteral("Bäckerei"))
                return row;
        }
        return -1;
    };
    search->setQuery(QStringLiteral("Backstube"));
    QTRY_VERIFY(bakerySuggestion() >= 0);
    const int bakeryRow = bakerySuggestion();
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, bakeryRow), Q_ARG(int, 2)));
    suggestion = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, suggestion),
                                          Q_ARG(int, bakeryRow)) && suggestion && suggestion->isVisible());
    const auto bakeryPosition = sceneCenter(suggestion);
    QTest::touchEvent(window, touch).press(0, bakeryPosition, window);
    QTest::touchEvent(window, touch).release(0, bakeryPosition, window);
    QTRY_COMPARE(search->category(), QStringLiteral("poi-type:shop/bakery"));
    auto *clearCategory = sceneItem(window->contentItem(), QStringLiteral("clearPoiCategory"));
    QVERIFY(clearCategory);
    QTRY_VERIFY(clearCategory->property("text").toString().contains(QStringLiteral("Bäckerei")));
    const auto recent = search->recentCategories();
    QVERIFY(std::any_of(recent.cbegin(), recent.cend(),
                         [](const auto &entry) { return entry.toMap().value(QStringLiteral("key")) == QStringLiteral("poi-type:shop/bakery"); }));
    saveScreenshot(window, QStringLiteral("phone-search-localized-bakery.png"));
    search->setCategory(QStringLiteral("poi-type:sustenance/biergarten"));
    search->setQuery({});
    QTRY_VERIFY_WITH_TIMEOUT(!search->busy(), 10000);
    const auto hasBeerGarden = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            if (search->data(search->index(row), titleRole).toString().contains(QStringLiteral("Biergarten")))
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasBeerGarden(), 10000);
    search->setCategory({});
    search->setQuery(QStringLiteral("supermarket"));
    const auto countSuggestions = [&](const QString &title) {
        int count = 0;
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == title)
                ++count;
        }
        return count;
    };
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("supermarket"))), 1);
    search->setQuery(QStringLiteral("mall"));
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("mall"))), 1);
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    search->setSettings(settings);
    const auto custom = search->saveCustomFilter({}, QStringLiteral("Defined other postcode"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}});
    QCOMPARE(custom, QStringLiteral("user_defined_other_postcode"));
    const auto customQuery = search->poiQuery(custom);
    QVERIFY(customQuery);
    QVERIFY(customQuery->categories.contains(QStringLiteral("shop")));
    const QString registryId = QStringLiteral("poi-type:user_defined_other/user_defined_other_postcode");
    const auto registryQuery = search->poiQuery(registryId);
    QVERIFY(registryQuery);
    QCOMPARE(registryQuery->categories.value(QStringLiteral("user_defined_other")),
             QStringList{QStringLiteral("user_defined_other_postcode")});
    search->setQuery(QStringLiteral("user_defined_other_postcode"));
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("user_defined_other_postcode"))), 1);
    search->selectCategory(registryId);
    QCOMPARE(search->category(), registryId);
    MapSearch reloaded;
    reloaded.setSettings(settings);
    const auto saved = reloaded.recentCategories();
    QVERIFY(std::any_of(saved.cbegin(), saved.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")).toString() == registryId;
    }));
    settings.setValue(QStringLiteral("search/recentPoiFilters"), QStringList{QStringLiteral("bakery"), custom});
    MapSearch legacy;
    legacy.setSettings(settings);
    const auto legacyRecent = legacy.recentCategories();
    QCOMPARE(legacyRecent.size(), 2);
    QCOMPARE(legacyRecent.at(0).toMap().value(QStringLiteral("key")).toString(), QStringLiteral("poi-type:shop/bakery"));
    QCOMPARE(legacyRecent.at(1).toMap().value(QStringLiteral("key")).toString(), custom);
}

void MapViewTest::preservesAddressQueryOnTouchReopen_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("compact") << 390;
    QTest::newRow("wide") << 1100;
}

void MapViewTest::preservesAddressQueryOnTouchReopen()
{
    QFETCH(int, width);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), width}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->width(), width);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *button) {
        QVERIFY(button && button->isVisible());
        const auto point = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto findAction = [](QQuickItem *root, QObject *action) {
        std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *parent) -> QQuickItem * {
            if (parent->isVisible() && parent->property("action").value<QObject *>() == action
                && parent->width() > 0 && parent->height() > 0)
                return parent;
            for (auto *child : parent->childItems())
                if (auto *match = find(child))
                    return match;
            return nullptr;
        };
        return find(root);
    };
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    const auto openSearch = [&] {
        auto *button = item("compactAction-searchAction");
        if (!button || !button->isVisible())
            button = findAction(window->contentItem(), searchAction);
        tap(button);
        QTRY_COMPARE(layers->property("depth").toInt(), 2);
        QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
        waitForLayers(window);
    };
    openSearch();
    auto *tabs = item("searchTabs");
    QVERIFY(tabs && tabs->isVisible());
    tap(item("searchAddress"));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    auto *query = item("placeQuery");
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    for (const char key : QByteArray("cafe"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_COMPARE(tabs->isVisible(), width == 1100);
    auto *closeAction = window->findChild<QObject *>(QStringLiteral("closeSearchAction"));
    QVERIFY(closeAction);
    QQuickItem *closeButton = nullptr;
    QTRY_VERIFY((closeButton = findAction(window->contentItem(), closeAction)));
    tap(closeButton);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    openSearch();
    query = item("placeQuery");
    tabs = item("searchTabs");
    QVERIFY(query && tabs);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_COMPARE(tabs->isVisible(), width == 1100);
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
}

void MapViewTest::clearsWideSearchHeaderAfterReopen()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1100}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->width(), 1100);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
    QTRY_VERIFY(item("searchTabs") && item("searchTabs")->isVisible());
    waitForLayers(window);
    auto *query = item("placeQuery");
    auto *tabs = item("searchTabs");
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto type = [window](const QByteArray &text) {
        for (const char key : text)
            QTest::keyClick(window, key);
    };
    const auto clear = [window] {
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Backspace);
    };
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    type("Luxembourg");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("Luxembourg"));
    QVERIFY(tabs->isVisible());
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(item("searchHistoryTab") && item("searchHistoryTab")->isVisible());

    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("wide-search-before-categories.png"));
    tap(item("searchCategories"));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 1);
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    type("cafe");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 1);
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 1);

    tap(item("searchAddress"));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    type("cafe");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    auto *page = query->parentItem();
    while (page && page->metaObject()->indexOfSignal("closeRequested()") < 0)
        page = page->parentItem();
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
    waitForLayers(window);
    query = item("placeQuery");
    tabs = item("searchTabs");
    QVERIFY(query && tabs);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
}

void MapViewTest::opensWideSearchHeaderWithinWindow()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1100}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->width(), 1100);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
    QTRY_VERIFY(item("searchTabs") && item("searchTabs")->isVisible());
    waitForLayers(window);
    auto *tabs = item("searchTabs");
    const auto bounds = [tabs] {
        return tabs->mapRectToScene(QRectF(0, 0, tabs->width(), tabs->height()));
    };
    QTRY_VERIFY(bounds().width() > 0 && bounds().height() > 0);
    QTRY_VERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds()));

    auto *query = item("placeQuery");
    auto *touch = QTest::createTouchDevice();
    auto point = sceneCenter(query);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(tabs->isVisible());
    auto *address = item("searchAddress");
    QVERIFY(address && address->isVisible());
    point = sceneCenter(address);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    point = sceneCenter(query);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(item("searchByCity") && item("searchByCity")->isVisible());
    QVERIFY(item("searchByPostcode") && item("searchByPostcode")->isVisible());
    QVERIFY(item("addressCoordinateSearch") && !item("addressCoordinateSearch")->isVisible());
    const auto cityRect = [item] {
        return item("searchByCity")->mapRectToScene(item("searchByCity")->boundingRect());
    };
    const auto postcodeRect = [item] {
        return item("searchByPostcode")->mapRectToScene(item("searchByPostcode")->boundingRect());
    };
    QTRY_VERIFY(cityRect().width() > 0 && postcodeRect().width() > 0
                && cityRect().right() <= postcodeRect().left());
    saveScreenshot(window, QStringLiteral("desktop-search-address-query.png"));

    window->resize(390, 720);
    QTRY_COMPARE(window->width(), 390);
    QTRY_VERIFY(!tabs->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("c"));
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    window->resize(1100, 720);
    QTRY_COMPARE(window->width(), 1100);
    QTRY_VERIFY(tabs->isVisible());
    QTRY_VERIFY(bounds().width() > 0 && bounds().height() > 0
                && QRectF(0, 0, window->width(), window->height()).contains(bounds()));
    QCOMPARE(query->property("text").toString(), QStringLiteral("c"));
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(item("clearPlaceQuery") && !item("clearPlaceQuery")->isVisible());
    QVERIFY(query->hasActiveFocus());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    QTRY_VERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds()));
}

void MapViewTest::opensHistoryFromWhitespaceSearchWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->width(), 390);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placeQuery") && item("searchTabs"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *tabs = item("searchTabs");
    auto *query = item("placeQuery");
    tap(item("searchCategories"));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 1);
    tap(query);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("  "));
    QVERIFY(tabs->isVisible());
    QVERIFY(item("clearPlaceQuery") && item("clearPlaceQuery")->isVisible());
    auto *historyTab = item("searchHistoryTab");
    QVERIFY(historyTab && historyTab->isVisible());
    tap(historyTab);
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(item("searchHistoryFilter") && item("searchHistoryFilter")->isVisible());
    QVERIFY(!item("clearPlaceQuery")->isVisible());
    QVERIFY(tabs->isVisible());
}

void MapViewTest::clearsCompactSearchQueryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QCOMPARE(window->width(), 390);

    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placeQuery") && item("searchTabs"));
    waitForLayers(window);
    auto *query = item("placeQuery");
    auto *tabs = item("searchTabs");
    auto *clear = item("clearPlaceQuery");
    QVERIFY(clear && !clear->isVisible());
    QVERIFY(tabs->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *button) {
        QVERIFY(button && button->isVisible());
        const auto position = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    for (const auto &tab : {qMakePair("searchCategories", 1), qMakePair("searchAddress", 3)}) {
        tap(item(tab.first));
        QTRY_COMPARE(tabs->property("currentIndex").toInt(), tab.second);
        tap(query);
        QTRY_VERIFY(query->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_C);
        QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
        QTRY_VERIFY(!tabs->isVisible());
        QTRY_VERIFY(clear->isVisible());
        auto *accessibleClear = QAccessible::queryAccessibleInterface(clear);
        QVERIFY(accessibleClear);
        QCOMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search query"));
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(clear->hasActiveFocus());
        saveScreenshot(window, QStringLiteral("phone-search-query-%1.png").arg(tab.second));
        tap(clear);
        QTRY_VERIFY(query->property("text").toString().isEmpty());
        QTRY_VERIFY(query->hasActiveFocus());
        QTRY_VERIFY(tabs->isVisible());
        QVERIFY(!clear->isVisible());
        QCOMPARE(tabs->property("currentIndex").toInt(), tab.second);
        saveScreenshot(window, QStringLiteral("phone-search-query-cleared-%1.png").arg(tab.second));
        if (tab.second == 1) {
            QTest::keyClick(window, Qt::Key_C);
            QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
            QTRY_VERIFY(!tabs->isVisible());
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Backspace);
            QTRY_VERIFY(query->property("text").toString().isEmpty());
            QTRY_VERIFY(tabs->isVisible());
            QCOMPARE(tabs->property("currentIndex").toInt(), tab.second);
        }
    }

    // The compact clear control must also be operable after keyboard focus.
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(clear->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(query->hasActiveFocus());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *page = query->parentItem();
    while (page && page->metaObject()->indexOfSignal("closeRequested()") < 0)
        page = page->parentItem();
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(searchAction, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(item("placeQuery") && item("searchTabs"));
    waitForLayers(window);
    query = item("placeQuery");
    tabs = item("searchTabs");
    clear = item("clearPlaceQuery");
    QVERIFY(query && tabs && clear);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    QTRY_VERIFY(clear->isVisible());
    tap(clear);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTest::keyClick(window, Qt::Key_A);
    QTest::keyClick(window, Qt::Key_F);
    QTest::keyClick(window, Qt::Key_E);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_VERIFY(!tabs->isVisible());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());
    QVERIFY(query->hasActiveFocus());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    window->setWidth(1100);
    QTRY_COMPARE(window->width(), 1100);
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QVERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());

    auto *firstTab = item("searchEverywhere");
    auto *lastTab = item("searchAddress");
    QVERIFY(firstTab && lastTab && firstTab->isVisible() && lastTab->isVisible());
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([&] { QGuiApplication::setLayoutDirection(originalDirection); });
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        const auto bounds = [tabs](QQuickItem *child) {
            return child->mapRectToItem(tabs, QRectF(0, 0, child->width(), child->height()));
        };
        // Wait for actual child placement, not merely the mirroring property.
        QTRY_VERIFY(direction == Qt::LeftToRight
                        ? bounds(firstTab).center().x() < bounds(lastTab).center().x()
                        : bounds(firstTab).center().x() > bounds(lastTab).center().x());
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY(!frame.isEmpty());
        const QRectF tabBarBounds(0, 0, tabs->width(), tabs->height());
        for (auto *child : {firstTab, lastTab}) {
            const auto rect = bounds(child);
            QVERIFY(rect.width() > 0 && rect.height() > 0);
            QVERIFY(tabBarBounds.contains(rect));
        }
        const auto sceneBounds = tabs->mapRectToScene(tabBarBounds);
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(sceneBounds));
    }
}

void MapViewTest::searchesLocalizedPoiFilters()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    const QLocale french(QLocale::French);
    // A missing entry in a supported locale falls back to the English resource.
    QVERIFY(poiTypePhrases(french).value(QStringLiteral("check_date")).toString().isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("check_date"), french), QStringLiteral("Check date"));
    // An unsupported locale uses the English phrase and its synonyms.
    const auto englishRestaurant = localizedPoiTypePhrases(QStringLiteral("restaurant"), QLocale(QLocale::English));
    QVERIFY(englishRestaurant.split(QLatin1Char(';')).contains(QStringLiteral("eatery")));
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("restaurant"), QLocale(QLocale::Polish)), englishRestaurant);
    // Ordinary keys are formatted as in Android's AbstractPoiType, not treated
    // as language variants merely because they contain a colon.
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("osmand_restaurant"), french),
             localizedPoiTypePhrases(QStringLiteral("restaurant"), french));
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("bicycle:track"), french),
             localizedPoiTypePhrases(QStringLiteral("bicycle_track"), french));
    QVERIFY(!localizedPoiTypePhrases(QStringLiteral("bicycle:track"), french).isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("restaurant:fr"), french), QString());
    QCOMPARE(poiTypePhrase(QStringLiteral("unknown_poi_type"), french), QStringLiteral("Unknown poi type"));
    QCOMPARE(poiTypePhrase(QStringLiteral("osmand_foot_prohibited_tunnel"), QLocale::c()),
             QStringLiteral("Foot prohibited tunnel"));
    // Android resource escaping must not leak into extracted POI labels.
    QCOMPARE(poiTypePhrase(QStringLiteral("birds_nest"), QLocale(QLocale::English)),
             QStringLiteral("Bird's nest"));
    QCOMPARE(poiTypePhrase(QStringLiteral("abandoned_poi"), french),
             QStringLiteral("Structure à l'abandon"));
    QCOMPARE(poiTypePhrase(QStringLiteral("node_networks"), QLocale(QLocale::Arabic)),
             QStringLiteral("مجموعة نقاط المشي الخلوي \"الهايكنق\"/ركوب الدراجات"));
    QLocale::setDefault(QLocale(QLocale::German));
    QCOMPARE(poiTypePhrase(QStringLiteral("parking")), QStringLiteral("Parkplatz"));
    MapSearch search;
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto titleRole = search.roleNames().key("placeTitle");
    const auto parkingSuggestions = [&] {
        int count = 0;
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, suggestionRole).toBool()
                && search.data(index, titleRole).toString() == u"Parking")
                ++count;
        }
        return count;
    };
    search.setQuery(QStringLiteral("Parkhaus"));
    QTRY_COMPARE(parkingSuggestions(), 1);
    // Restaurant is found by a German synonym while retaining its display title.
    search.setQuery(QStringLiteral("Gasthaus"));
    const auto restaurantSuggestions = [&] {
        int count = 0;
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, suggestionRole).toBool()
                && search.data(index, titleRole).toString() == u"Restaurant")
                ++count;
        }
        return count;
    };
    QTRY_COMPARE(restaurantSuggestions(), 1);
    // Verify the actual core catalog and English phrase used by this query.
    const auto resources = OsmAnd::getCoreResourcesProvider();
    QVERIFY(resources);
    QXmlStreamReader xml(resources->getResource(QStringLiteral("poi/poi_types.xml")));
    bool descriptionIsTextAdditional = false;
    QSet<QString> nonTopCategories;
    QSet<QString> visibleTypes;
    QSet<QString> topFilters;
    QSet<QString> allFilters;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto attributes = xml.attributes();
            const auto name = attributes.value(u"name").toString();
            if (xml.name() == u"poi_category" && attributes.value(u"top") != u"true"
                && name != u"osmwiki" && name != u"other")
                nonTopCategories.insert(name);
            if (xml.name() == u"poi_type" && attributes.value(u"hidden") != u"true"
                && !attributes.hasAttribute(u"deprecated_of"))
                visibleTypes.insert(name);
            if (xml.name() == u"poi_filter" && attributes.value(u"top") == u"true")
                topFilters.insert(name);
            if (xml.name() == u"poi_filter")
                allFilters.insert(name);
        }
        if (xml.isStartElement() && xml.name() == u"poi_additional"
            && xml.attributes().value(u"name") == u"description"
            && xml.attributes().value(u"type") == u"text")
            descriptionIsTextAdditional = true;
    }
    QVERIFY(!xml.hasError());
    QVERIFY(descriptionIsTextAdditional);
    QVERIFY(nonTopCategories.contains(QStringLiteral("user_defined_other")));
    QVERIFY(!nonTopCategories.contains(QStringLiteral("other")));
    QVERIFY((nonTopCategories & visibleTypes).isEmpty());
    QVERIFY((nonTopCategories & topFilters).isEmpty());
    QVERIFY((nonTopCategories & allFilters).isEmpty());
    QLocale::setDefault(QLocale(QLocale::English));
    QCOMPARE(poiTypePhrase(QStringLiteral("description")), QStringLiteral("Description"));
    // The existing Restaurant suggestion makes the following model reset observable.
    QSignalSpy refreshed(&search, &QAbstractItemModel::modelReset);
    search.setQuery(QStringLiteral("description"));
    QTRY_COMPARE(refreshed.count(), 1);
    for (int row = 0; row < search.rowCount(); ++row) {
        const auto index = search.index(row);
        QVERIFY(!search.data(index, suggestionRole).toBool()
                || search.data(index, titleRole).toString() != QLatin1String("Description"));
    }
    QLocale::setDefault(QLocale(QLocale::German));
    search.selectCategory(QStringLiteral("parking"));
    QCOMPARE(search.category(), QStringLiteral("parking"));
    search.setCategory({});
    QLocale::setDefault(QLocale(QLocale::French));
    search.setQuery(QStringLiteral("stationnement"));
    QTRY_COMPARE(parkingSuggestions(), 1);
    search.setQuery(QStringLiteral("parking"));
    QTRY_COMPARE(parkingSuggestions(), 1);
    QLocale::setDefault(QLocale(QLocale::German));
    search.setQuery(QStringLiteral("definitely-not-a-poi-filter"));
    QTRY_COMPARE(parkingSuggestions(), 0);

    QLocale::setDefault(QLocale(QLocale::English));
    const auto categoriesBefore = search.categories();
    // Model independent translated names for the same raw Android key.
    const QList<MapSearch::PoiSuggestionCandidate> collision{
        {QStringLiteral("shared"), QStringLiteral("poi-category:shared"), QStringLiteral("Catégorie traduite"),
         {QStringLiteral("Catégorie traduite"), QStringLiteral("station commune")}},
        {QStringLiteral("shared"), QStringLiteral("poi-filter:test/shared"), QStringLiteral("Gare filtrée"),
         {QStringLiteral("Gare filtrée"), QStringLiteral("station commune")}},
        {QStringLiteral("shared"), QStringLiteral("poi-type:test/shared"), QStringLiteral("Terminal traduit"),
         {QStringLiteral("Terminal traduit"), QStringLiteral("station commune")}}
    };
    const auto collisionIds = [&](const QString &query) {
        QStringList ids;
        for (const auto &result : MapSearch::matchingPoiSuggestions(collision, query))
            ids.append(result.categorySuggestion);
        return ids;
    };
    QCOMPARE(collisionIds(QStringLiteral("Catégorie")), QStringList{QStringLiteral("poi-category:shared")});
    QCOMPARE(collisionIds(QStringLiteral("Gare")), QStringList{QStringLiteral("poi-filter:test/shared")});
    QCOMPARE(collisionIds(QStringLiteral("station")), QStringList{QStringLiteral("poi-type:test/shared")});
    QCOMPARE(collisionIds(QStringLiteral("Terminal")), QStringList{QStringLiteral("poi-type:test/shared")});
    QVERIFY(collisionIds(QStringLiteral("absent")).isEmpty());
    search.setQuery(QStringLiteral("Tourist attraction"));
    QStringList attractions;
    for (const auto &result : search.localResults()) {
        if (result.title == QStringLiteral("Tourist attraction"))
            attractions.append(result.categorySuggestion);
    }
    QCOMPARE(attractions, QStringList{QStringLiteral("poi-type:tourism/attraction")});
    const auto water = search.poiQuery(QStringLiteral("poi-filter:man_made/water_filter"));
    QVERIFY(water.has_value());
    QCOMPARE(water->categories.size(), 3);
    QCOMPARE(water->categories.value(QStringLiteral("natural")), QStringList{QStringLiteral("spring")});
    QCOMPARE(water->categories.value(QStringLiteral("service")), QStringList{QStringLiteral("water_tap")});
    const auto taps = water->categories.value(QStringLiteral("man_made"));
    QCOMPARE(QSet<QString>(taps.cbegin(), taps.cend()),
             (QSet<QString>{QStringLiteral("water_well"), QStringLiteral("drinking_water"),
                            QStringLiteral("watering_place")}));
    search.setQuery(QStringLiteral("Air transport"));
    const auto airRow = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, suggestionRole).toBool()
                && search.data(index, titleRole).toString() == u"Air transport")
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(airRow() >= 0);
    search.enterCategorySuggestion(airRow());
    const auto id = QStringLiteral("poi-filter:transportation/air_transport");
    QCOMPARE(search.category(), id);
    QCOMPARE(search.categoryTitle(id), QStringLiteral("Air transport"));
    const auto selected = search.poiQuery(id);
    QVERIFY(selected.has_value());
    QCOMPARE(selected->categories.size(), 1);
    const auto types = selected->categories.value(QStringLiteral("transportation"));
    QCOMPARE(QSet<QString>(types.cbegin(), types.cend()),
             (QSet<QString>{QStringLiteral("aerodrome"), QStringLiteral("helipad"),
                            QStringLiteral("runway"), QStringLiteral("aeroway_terminal"),
                            QStringLiteral("aeroway_gate"), QStringLiteral("spaceport")}));
    QCOMPARE(search.categories(), categoriesBefore);
    const auto filterRecent = search.recentCategories();
    QVERIFY(std::any_of(filterRecent.cbegin(), filterRecent.cend(),
                        [&](const auto &entry) { return entry.toMap().value(QStringLiteral("key")) == id; }));
    search.setCategory({});
    search.setQuery({});
    QTRY_VERIFY(search.localResults().isEmpty());

    QLocale::setDefault(QLocale(QLocale::French));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("categories.ini")), QSettings::IniFormat);
    search.setSettings(settings);
    const auto available = search.categories();
    const auto categoryRow = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, suggestionRole).toBool()
                && search.data(index, titleRole).toString() == u"Transport")
                return row;
        }
        return -1;
    };
    search.setQuery(QStringLiteral("Transport"));
    QTRY_VERIFY(categoryRow() >= 0);
    search.enterCategorySuggestion(categoryRow());
    const auto categoryId = QStringLiteral("poi-category:transportation");
    QCOMPARE(search.category(), categoryId);
    QCOMPARE(search.categoryTitle(categoryId), QStringLiteral("Transport"));
    const auto categoryQuery = search.poiQuery(categoryId);
    QVERIFY(categoryQuery.has_value());
    QCOMPARE(categoryQuery->categories.size(), 1);
    QVERIFY(categoryQuery->categories.contains(QStringLiteral("transportation")));
    QVERIFY(categoryQuery->categories.value(QStringLiteral("transportation")).isEmpty());
    QCOMPARE(search.categories(), available);
    const auto recent = search.recentCategories();
    QVERIFY(std::any_of(recent.cbegin(), recent.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")) == categoryId;
    }));
    settings.sync();
    MapSearch reloaded;
    reloaded.setSettings(settings);
    const auto persisted = reloaded.recentCategories();
    QVERIFY(std::any_of(persisted.cbegin(), persisted.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")) == categoryId;
    }));
    search.setCategory({});
    search.setQuery({});
    QVERIFY(search.localResults().isEmpty());
    QLocale::setDefault(QLocale(QLocale::English));
    search.setQuery(QStringLiteral("Transportation"));
    const auto english = search.localResults();
    QVERIFY(std::any_of(english.cbegin(), english.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == categoryId && entry.title == u"Transportation";
    }));
    const auto duplicate = search.saveCustomFilter({}, QStringLiteral("Transportation"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}});
    QVERIFY(!duplicate.isEmpty());
    const auto collisions = search.localResults();
    const auto countId = [&](const auto &entries, const QString &id) {
        return std::count_if(entries.cbegin(), entries.cend(), [&](const auto &entry) {
            return entry.title == u"Transportation" && entry.categorySuggestion == id;
        });
    };
    QCOMPARE(countId(collisions, categoryId), 1);
    QCOMPARE(countId(collisions, duplicate), 1);
    const auto customQuery = search.poiQuery(duplicate);
    QVERIFY(customQuery);
    QCOMPARE(customQuery->categories.size(), 1);
    QVERIFY(customQuery->categories.contains(QStringLiteral("shop")));
    QVERIFY(customQuery->categories.value(QStringLiteral("shop")).isEmpty());
    QVERIFY(!customQuery->categories.contains(QStringLiteral("transportation")));
    search.setQuery(QStringLiteral("education"));
    const auto education = search.localResults();
    const auto educationId = QStringLiteral("poi-category:education");
    QCOMPARE(std::count_if(education.cbegin(), education.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == educationId;
    }), 1);
    const auto educationQuery = search.poiQuery(educationId);
    QVERIFY(educationQuery);
    QVERIFY(educationQuery->categories.contains(QStringLiteral("education")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:other")));
    // Android creates a synthetic map category named "Other"; it is not
    // the packaged user_defined_other category.
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:Other")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:fee")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:shop")));
    const auto otherId = QStringLiteral("poi-category:user_defined_other");
    search.setQuery(QStringLiteral("user_defined_other"));
    const auto otherRows = search.localResults();
    QCOMPARE(std::count_if(otherRows.cbegin(), otherRows.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == otherId;
    }), 1);
    const auto otherRow = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            if (search.data(search.index(row), suggestionRole).toBool()
                && search.data(search.index(row), titleRole).toString()
                    == poiTypePhrase(QStringLiteral("user_defined_other")))
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(otherRow() >= 0);
    search.enterCategorySuggestion(otherRow());
    QCOMPARE(search.category(), otherId);
    const auto otherQuery = search.poiQuery(otherId);
    QVERIFY(otherQuery);
    QCOMPARE(otherQuery->categories.size(), 1);
    QVERIFY(otherQuery->categories.contains(QStringLiteral("user_defined_other")));
    QVERIFY(otherQuery->categories.value(QStringLiteral("user_defined_other")).isEmpty());

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(QStringLiteral(OSMLIN_TEST_MAP)));
    search.setCenter(QPointF(24.105, 56.95));
    search.setCollection(collection);
    search.setQuery({});
    search.selectCategory(categoryId);
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 10000);
    const auto hasTransport = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            if (search.historyPoiMetadata(row).value(QStringLiteral("poiCategoryKey")).toString()
                == QStringLiteral("transportation"))
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasTransport(), 10000);
}

void MapViewTest::searchesEnglishFallbackPoiTypeSuggestions()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    const QLocale french(QLocale::French);
    QVERIFY(poiTypePhrases(french).value(QStringLiteral("historic_building")).toString().isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("historic_building"), french),
             QStringLiteral("Historic building"));

    QLocale::setDefault(french);
    MapSearch search;
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto titleRole = search.roleNames().key("placeTitle");
    const auto matchingTitleRows = [&] {
        QPair<int, int> counts;
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, titleRole).toString() == u"Historic building") {
                if (search.data(index, suggestionRole).toBool())
                    ++counts.first;
                else
                    ++counts.second;
            }
        }
        return counts;
    };

    search.setQuery(QStringLiteral("Historic building"));
    QTRY_COMPARE(matchingTitleRows().first, 1);
    QCOMPARE(matchingTitleRows().second, 0);
}

void MapViewTest::storesCustomPoiFilters()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    const QString category = QStringLiteral("sustenance");
    const QString type = QStringLiteral("biergarten");
    const QString title = QStringLiteral("Beer gardens");
    const QVariantMap all{{category, QVariant::fromValue(nullptr)}};
    QVERIFY(search.saveCustomFilter({}, title, {}, {}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, title, {}, {{category, QStringList{}}}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, title, {}, {{category, QStringList{QStringLiteral("unknown")}}}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, QStringLiteral("  "), {}, all).isEmpty());
    QVERIFY(search.saveCustomFilter(QStringLiteral("shop"), title, {}, all).isEmpty());
    QVERIFY(!search.removeCustomFilter(QStringLiteral("shop")));
    const auto id = search.saveCustomFilter({}, title, {}, all);
    QCOMPARE(id, QStringLiteral("user_beer_gardens"));
    QVERIFY(search.customFilter(id).value(QStringLiteral("categories")).toMap().value(category).isNull());
    const QVariantMap subset{{category, QStringList{type, type, QStringLiteral("unknown")}}};
    QVERIFY(search.saveCustomFilter({}, title, QStringLiteral("ignored"), subset).isEmpty());
    QCOMPARE(search.customFilter(id).value(QStringLiteral("name")).toString(), QString());
    QCOMPARE(search.saveCustomFilter(id, title, QStringLiteral("  Am   Ufer "), subset), id);
    QCOMPARE(search.customFilter(id).value(QStringLiteral("name")).toString(), QStringLiteral("Am Ufer"));
    QCOMPARE(search.customFilter(id).value(QStringLiteral("categories")).toMap().value(category).toStringList(),
             QStringList{type});
    const QVariantMap conditions{{QStringLiteral("openNow"), true},
                                 {QStringLiteral("attributes"), QVariantMap{
                                     {QStringLiteral("wheelchair_accessibility"),
                                      QStringList{QStringLiteral("wheelchair_yes"), QStringLiteral("invalid")}},
                                     {QStringLiteral("fee"), QStringList{QStringLiteral("fee_no")}},
                                     {QStringLiteral("invalid"), QStringList{QStringLiteral("invalid")}}}}};
    QCOMPARE(search.saveCustomFilter(id, QStringLiteral("Riverside"), QStringLiteral("Ufer"), subset, conditions), id);
    const auto savedConditions = search.customFilter(id).value(QStringLiteral("conditions")).toMap();
    QVERIFY(savedConditions.value(QStringLiteral("openNow")).toBool());
    const QVariantMap expectedAttributes{{QStringLiteral("wheelchair_accessibility"),
                                          QStringList{QStringLiteral("wheelchair_yes")}}};
    QCOMPARE(savedConditions.value(QStringLiteral("attributes")).toMap(), expectedAttributes);

    QSettings reloadedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch reloaded;
    reloaded.setSettings(reloadedSettings);
    QCOMPARE(reloaded.customFilter(id), search.customFilter(id));
    QCOMPARE(reloaded.customFilter(id).value(QStringLiteral("title")).toString(), QStringLiteral("Riverside"));
    reloaded.setCategory(id);
    QCOMPARE(reloaded.category(), id);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    reloaded.selectCategory(id);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(reloaded.recentCategories().size(), 2);
    QCOMPARE(reloaded.recentCategories().at(0).toMap().value(QStringLiteral("key")).toString(),
             QStringLiteral("sustenance"));
    reloaded.selectCategory(QStringLiteral("not-a-filter"));
    QCOMPARE(reloaded.recentCategories().size(), 2);
    reloadedSettings.sync();
    QSettings recentSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch recentReload;
    recentReload.setSettings(recentSettings);
    QCOMPARE(recentReload.recentCategories(), reloaded.recentCategories());
    recentReload.removeRecentCategory(QStringLiteral("missing"));
    QCOMPARE(recentReload.recentCategories().size(), 2);
    recentReload.removeRecentCategory(id);
    QCOMPARE(recentReload.recentCategories().size(), 1);
    QVERIFY(!recentReload.customFilter(id).isEmpty());
    recentSettings.sync();
    QSettings removedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch removedRecent;
    removedRecent.setSettings(removedSettings);
    QCOMPARE(removedRecent.recentCategories(), recentReload.recentCategories());
    recentReload.selectCategory(id);
    recentSettings.setValue(QStringLiteral("search/historyEnabled"), false);
    recentReload.selectCategory(QStringLiteral("shop"));
    QCOMPARE(recentReload.recentCategories().size(), 2);
    recentReload.clearRecentCategories();
    QVERIFY(recentReload.recentCategories().isEmpty());
    recentSettings.sync();
    QSettings clearedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch cleared;
    cleared.setSettings(clearedSettings);
    QVERIFY(cleared.recentCategories().isEmpty());
    QVERIFY(!cleared.customFilter(id).isEmpty());
    recentSettings.setValue(QStringLiteral("search/historyEnabled"), true);
    recentReload.selectCategory(QStringLiteral("shop"));
    QCOMPARE(recentReload.recentCategories().size(), 1);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    reloaded.selectCategory(id);
    reloaded.setCategory(id);
    QVERIFY(reloaded.removeCustomFilter(id));
    QVERIFY(reloaded.category().isEmpty());
    MapSearch afterRemoval;
    afterRemoval.setSettings(reloadedSettings);
    QVERIFY(afterRemoval.customFilter(id).isEmpty());
    QCOMPARE(afterRemoval.recentCategories().size(), 1);

    QSettings blocked(QStringLiteral("/dev/null/poi.ini"), QSettings::IniFormat);
    MapSearch writeFailed;
    writeFailed.setSettings(blocked);
    QVERIFY(writeFailed.saveCustomFilter({}, title, {}, all).isEmpty());
    QVERIFY(!writeFailed.filterError().isEmpty());
    QVERIFY(writeFailed.customFilter(id).isEmpty());
    writeFailed.selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(writeFailed.category(), QStringLiteral("sustenance"));
    QVERIFY(writeFailed.recentCategories().isEmpty());
    QVERIFY(!writeFailed.filterError().isEmpty());
    QVERIFY(!blocked.contains(QStringLiteral("search/recentPoiFilters")));

    // Both stores retain their data when either half of a coupled clear fails.
    QSettings blockedClear(QStringLiteral("/dev/null/clear.ini"), QSettings::IniFormat);
    blockedClear.setValue(QStringLiteral("search/recentPoiFilters"), QStringList{QStringLiteral("sustenance")});
    MapSearch blockedSearch;
    blockedSearch.setSettings(blockedClear);
    SearchHistory validHistory(directory.filePath(QStringLiteral("clear-history.json")), nullptr);
    QVERIFY(validHistory.record(QStringLiteral("Place"), {}, QPointF(1, 2)));
    QVERIFY(!blockedSearch.clearSearchHistory(&validHistory));
    QCOMPARE(validHistory.rowCount(), 1);
    QCOMPARE(blockedSearch.recentCategories().size(), 1);

    QSettings rollbackSettings(directory.filePath(QStringLiteral("clear-rollback.ini")), QSettings::IniFormat);
    MapSearch rollbackSearch;
    rollbackSearch.setSettings(rollbackSettings);
    rollbackSearch.selectCategory(QStringLiteral("sustenance"));
    QFile corrupt(directory.filePath(QStringLiteral("corrupt-history.json")));
    QVERIFY(corrupt.open(QIODevice::WriteOnly));
    QCOMPARE(corrupt.write("invalid"), qint64(7));
    corrupt.close();
    SearchHistory corruptHistory(corrupt.fileName(), nullptr);
    QVERIFY(!rollbackSearch.clearSearchHistory(&corruptHistory));
    QCOMPARE(rollbackSearch.recentCategories().size(), 1);
    QSettings rollbackReload(rollbackSettings.fileName(), QSettings::IniFormat);
    MapSearch restoredSearch;
    restoredSearch.setSettings(rollbackReload);
    QCOMPARE(restoredSearch.recentCategories().size(), 1);
    QVERIFY(corrupt.open(QIODevice::ReadOnly));
    QCOMPARE(corrupt.readAll(), QByteArray("invalid"));
    QVERIFY(rollbackSearch.clearSearchHistory(&validHistory));
    QCOMPARE(validHistory.rowCount(), 0);
    QVERIFY(rollbackSearch.recentCategories().isEmpty());

    QSettings pluginSettings(directory.filePath(QStringLiteral("plugin.ini")), QSettings::IniFormat);
    const auto pluginKey = QStringLiteral("plugin:example/food");
    pluginSettings.setValue(QStringLiteral("search/recentPoiFilters"),
                            QStringList{QStringLiteral("deleted-filter"), pluginKey, pluginKey,
                                        QStringLiteral("sustenance")});
    MapSearch latePlugin;
    latePlugin.setSettings(pluginSettings);
    QCOMPARE(latePlugin.recentCategories().size(), 1);
    latePlugin.setPluginFilters(QStringLiteral("example"), {{pluginKey, {QStringLiteral("Plugin food"), {},
        {{QStringLiteral("sustenance"), {}}}, {}}}});
    QCOMPARE(latePlugin.recentCategories().size(), 2);
    QCOMPARE(latePlugin.recentCategories().first().toMap().value(QStringLiteral("key")).toString(), pluginKey);
    latePlugin.setPluginFilters(QStringLiteral("example"), {});
    QCOMPARE(latePlugin.recentCategories().size(), 1);
    latePlugin.clearRecentCategories();
    latePlugin.setPluginFilters(QStringLiteral("example"), {{pluginKey, {QStringLiteral("Plugin food"), {},
        {{QStringLiteral("sustenance"), {}}}, {}}}});
    QVERIFY(latePlugin.recentCategories().isEmpty());
    latePlugin.setCategory(QStringLiteral("sustenance"));
    QVERIFY(!latePlugin.canSearchMore());
    latePlugin.searchMore();
    QCOMPARE(latePlugin.searchRadius(), 10000);
}

void MapViewTest::matchesCustomPoiConditions()
{
    // Android checks the selected additional key first; a raw tag is not a
    // substitute for a non-text additional, even when its value matches.
    const auto conflictTime = QDateTime(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
    const auto rawKey = QStringLiteral("wheelchair");
    const auto selectedKey = QStringLiteral("wheelchair_yes");
    PoiConditions conflict;
    conflict.groups.insert(rawKey, {{selectedKey, rawKey, QStringLiteral("yes")}});
    OsmAnd::Amenity conflictingPlace(nullptr);
    conflictingPlace.decodedValuesOverride.insert(rawKey, QStringLiteral("yes"));
    QVERIFY(!conflict.matches(conflictingPlace, conflictTime));
    conflictingPlace.decodedValuesOverride.insert(selectedKey, QStringLiteral(""));
    conflictingPlace.decodedValuesOverride[rawKey] = QStringLiteral("no");
    QVERIFY(conflict.matches(conflictingPlace, conflictTime));
    conflictingPlace.decodedValuesOverride.remove(selectedKey);
    QVERIFY(!conflict.matches(conflictingPlace, conflictTime));

    OsmAnd::Amenity place(nullptr);
    place.nativeName = QStringLiteral("Local name");
    place.localizedNames.insert(QStringLiteral("name:de"), QStringLiteral("Deutscher Name"));
    place.decodedValuesOverride.insert(QStringLiteral("alt_name:fr"), QStringLiteral("Ancien; Autre"));
    place.decodedValuesOverride.insert(QStringLiteral("alt_name"), QStringLiteral("Historic"));
    const auto details = OsmPoiEdits::details(place);
    QVERIFY(!details.contains(QStringLiteral("contacts")));
    place.decodedValuesOverride.insert(QStringLiteral("phone"), QStringLiteral(" +1 234 ; , 555-123 "));
    place.decodedValuesOverride.insert(QStringLiteral("email"), QStringLiteral("a@example.org; b@example.org"));
    place.decodedValuesOverride.insert(QStringLiteral("website"), QStringLiteral("example.org; javascript:alert(1)"));
    const auto contacts = OsmPoiEdits::details(place).value(QStringLiteral("contacts")).toList();
    QCOMPARE(contacts.size(), 3);
    const auto phones = contacts.at(0).toMap().value(QStringLiteral("choices")).toList();
    QCOMPARE(phones.size(), 2);
    QCOMPARE(phones.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("+1 234"));
    QCOMPARE(phones.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("tel:+1234"));
    QCOMPARE(contacts.at(1).toMap().value(QStringLiteral("choices")).toList().size(), 2);
    QCOMPARE(OsmPoiEdits::contactUrl(QStringLiteral("email"), QStringLiteral("a@example.org")).toString(),
             QStringLiteral("mailto:a@example.org"));
    const auto sites = contacts.at(2).toMap().value(QStringLiteral("choices")).toList();
    QCOMPARE(sites.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.org"));
    QVERIFY(sites.at(1).toMap().value(QStringLiteral("url")).toString().isEmpty());
    QVERIFY(OsmPoiEdits::contactUrl(QStringLiteral("phone"), QStringLiteral("123?x=1")).isEmpty());
    QVERIFY(OsmPoiEdits::contactUrl(QStringLiteral("email"), QStringLiteral("a@example.org?subject=x")).isEmpty());
    QVERIFY(OsmPoiEdits::contactUrl(QStringLiteral("website"), QStringLiteral("https://user@example.org")).isEmpty());
    QVERIFY(OsmPoiEdits::contactUrl(QStringLiteral("website"), QStringLiteral("file:///etc/passwd")).isEmpty());
    QCOMPARE(details.value(QStringLiteral("names")).toMap().value(QStringLiteral("de")).toString(),
             QStringLiteral("Deutscher Name"));
    QCOMPARE(details.value(QStringLiteral("alternateNames")).toMap().value(QStringLiteral("fr")).toString(),
             QStringLiteral("Ancien; Autre"));
    QVERIFY(OsmPoiEdits::matchesName(place, QStringLiteral("Autre")));
    QVERIFY(OsmPoiEdits::matchesName(place, QStringLiteral("Historic")));
    QVERIFY(!OsmPoiEdits::matchesName(place, QStringLiteral("Missing")));
    place.decodedValuesOverride.insert(QStringLiteral("wikidata"), QStringLiteral("Q243"));
    place.decodedValuesOverride.insert(QStringLiteral("operator"), QStringLiteral("Example Operator"));
    QVERIFY(OsmPoiEdits::matchesName(place, QStringLiteral("Q243")));
    QVERIFY(OsmPoiEdits::matchesName(place, QStringLiteral("Operator")));
    QVERIFY(!OsmPoiEdits::matchesName(place, QStringLiteral("Q244")));
    QVERIFY(OsmPoiEdits::matchesName(place, QStringLiteral("Attraction Q243"), QStringLiteral("Attraction")));
    QVERIFY(!OsmPoiEdits::matchesName(place, QStringLiteral("Attraction Q244"), QStringLiteral("Attraction")));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Deutsch"), false),
             QStringLiteral("Deutscher Name"));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Autre"), true),
             QStringLiteral("Autre"));
    QVERIFY(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Local"), true).isEmpty());
    QVERIFY(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), {}, false).isEmpty());
    QVERIFY(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Deutsch"), true).isEmpty());
    place.decodedValuesOverride.insert(QStringLiteral("brand"), QStringLiteral("Example Brand"));
    place.decodedValuesOverride.insert(QStringLiteral("ref"), QStringLiteral("AB123"));
    place.decodedValuesOverride.insert(QStringLiteral("wikidata"), QStringLiteral("Q123456"));
    place.decodedValuesOverride.insert(QStringLiteral("artist_name"), QStringLiteral("Excluded Artist"));
    place.decodedValuesOverride.insert(QStringLiteral("addr:housename"), QStringLiteral("Excluded House"));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Example"), true),
             QStringLiteral("Example Brand"));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("AB123"), true),
             QStringLiteral("AB123"));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Q123456"), true),
             QStringLiteral("Q123456"));
    QVERIFY(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Excluded"), true).isEmpty());
    QVERIFY(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Operator"), true).isEmpty());
    place.decodedValuesOverride.insert(QStringLiteral("official_name"), QStringLiteral("Matching official"));
    place.decodedValuesOverride.insert(QStringLiteral("brand"), QStringLiteral("Matching brand"));
    QCOMPARE(OsmPoiEdits::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Matching"), true),
             QStringLiteral("Matching brand"));
    const QDateTime midday(QDate(2026, 11, 30), QTime(12, 0), QTimeZone::UTC);
    const auto hours = QStringLiteral("opening_hours");
    QVERIFY(!details.contains(QStringLiteral("openingHours")));
    const auto weekdayHours = QStringLiteral("Mo-Fr 10:00-14:00");
    QCOMPARE(PoiConditions::openingStatus(weekdayHours, midday), std::optional<bool>(true));
    QCOMPARE(PoiConditions::openingStatus(weekdayHours, midday.addSecs(3 * 3600)), std::optional<bool>(false));
    QVERIFY(!PoiConditions::openingStatus(QStringLiteral("unknown"), midday));
    QVERIFY(!PoiConditions::openingStatus(weekdayHours, QDateTime()));
    place.decodedValuesOverride[hours] = QStringLiteral("unknown");
    const auto unparsed = OsmPoiEdits::details(place);
    QCOMPARE(unparsed.value(QStringLiteral("openingHours")).toString(), QStringLiteral("unknown"));
    QVERIFY(!unparsed.contains(QStringLiteral("openNow")));
    place.decodedValuesOverride[hours] = QStringLiteral("24/7");
    const auto alwaysOpen = OsmPoiEdits::details(place);
    QCOMPARE(alwaysOpen.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
    QCOMPARE(alwaysOpen.value(QStringLiteral("openNow")), QVariant(true));
    place.decodedValuesOverride.remove(hours);
    const auto wheelchair = QStringLiteral("wheelchair");
    const auto seating = QStringLiteral("outdoor_seating");
    const auto cuisine = QStringLiteral("cuisine");
    const auto wheelchairYes = QStringLiteral("wheelchair_yes");
    const auto wheelchairLimited = QStringLiteral("wheelchair_limited");
    const auto seatingYes = QStringLiteral("outdoor_seating_yes");
    const auto cuisineRegional = QStringLiteral("cuisine_regional");
    PoiConditions conditions;
    QVERIFY(conditions.matches(place, midday));
    conditions.openNow = true;
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Fr 10:00-14:00");
    QVERIFY(conditions.matches(place, midday));
    QVERIFY(!conditions.matches(place, midday.addSecs(3 * 3600)));
    QVERIFY(!conditions.matches(place, midday.addDays(5)));
    place.decodedValuesOverride[hours] = QStringLiteral("unknown");
    QVERIFY(!conditions.matches(place, midday));
    conditions.openAlways = true;
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Fr 10:00-14:00");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Su 00:00-24:00");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("24/7");
    conditions.groups.insert(wheelchair, {
        {wheelchairYes, wheelchair, QStringLiteral("yes")},
        {wheelchairLimited, wheelchair, QStringLiteral("limited")}});
    conditions.groups.insert(seating, {{seatingYes, seating, QStringLiteral("yes")}});
    conditions.groups.insert(cuisine, {{cuisineRegional, cuisine, QStringLiteral("regional"), true}});
    place.decodedValuesOverride[wheelchairLimited] = QStringLiteral("");
    place.decodedValuesOverride[cuisine] = QStringLiteral("german; REGIONAL ");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[seatingYes] = QStringLiteral("yes");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride.remove(wheelchairLimited);
    place.decodedValuesOverride[wheelchair] = QStringLiteral("yes");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[wheelchairYes] = QStringLiteral("yes");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride[cuisine] = QStringLiteral("german; regionally inspired");
    QVERIFY(!conditions.matches(place, midday));

}

void MapViewTest::editsCustomPoiFiltersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    map->search()->setSettings(settings);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, {13.73815, 51.04933}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    tap("searchCategories");
    QTRY_VERIFY(item("newCustomPoiFilter") && item("newCustomPoiFilter")->isVisible());
    tap("newCustomPoiFilter");
    QTRY_VERIFY(item("customPoiFilterTitle") && item("customPoiFilterTitle")->isVisible());
    tap("saveCustomPoiFilter");
    QTRY_VERIFY(!map->search()->filterError().isEmpty());
    QVERIFY(item("customPoiFilterTitle")->setProperty("text", QStringLiteral("Beer gardens")));
    QVERIFY(item("customPoiCategoryQuery")->setProperty("text", QStringLiteral("Food")));
    QTRY_VERIFY(item("customPoiCategory-sustenance") && item("customPoiCategory-sustenance")->isVisible());
    tap("customPoiCategory-sustenance");
    QTRY_VERIFY(item("customPoiTypeQuery") && item("customPoiTypeQuery")->isVisible());
    QTRY_VERIFY(item("confirmCustomPoiTypes") && item("confirmCustomPoiTypes")->isVisible());
    QVERIFY(item("customPoiTypeQuery")->setProperty("text", QStringLiteral("Biergarten")));
    QTRY_VERIFY(item("customPoiType-biergarten") && item("customPoiType-biergarten")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-types.png"));
    tap("customPoiType-biergarten");
    QTRY_VERIFY(item("customPoiType-biergarten")->property("checked").toBool());
    tap("confirmCustomPoiTypes");
    QTRY_VERIFY(!item("customPoiTypeQuery") || !item("customPoiTypeQuery")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-filter.png"));
    tap("saveCustomPoiFilter");
    const auto id = QStringLiteral("user_beer_gardens");
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    QVERIFY(map->search()->rowCount() > 0);
    const auto detailRole = map->search()->roleNames().key("placeDetail");
    const auto titleRole = map->search()->roleNames().key("placeTitle");
    for (int row = 0; row < map->search()->rowCount(); ++row) {
        const auto index = map->search()->index(row);
        const auto detail = map->search()->data(index, detailRole).toString();
        const auto title = map->search()->data(index, titleRole).toString();
        QVERIFY(detail == QStringLiteral("Biergarten") || title == QStringLiteral("Biergarten"));
    }
    tap("clearPoiCategory");
    QTRY_VERIFY(item("removeRecentPoiCategory-user_beer_gardens") && item("removeRecentPoiCategory-user_beer_gardens")->isVisible());
    tap("removeRecentPoiCategory-user_beer_gardens");
    QTRY_VERIFY(!item("removeRecentPoiCategory-user_beer_gardens")
                || !item("removeRecentPoiCategory-user_beer_gardens")->isVisible());
    QVERIFY(!map->search()->customFilter(id).isEmpty());
    QTRY_VERIFY(item("editCustomPoiFilter-user_beer_gardens") && item("editCustomPoiFilter-user_beer_gardens")->isVisible());
    tap("editCustomPoiFilter-user_beer_gardens");
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    tap("customPoiConditions");
    QTRY_VERIFY(item("customPoiOpenAlways") && item("customPoiOpenAlways")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap("customPoiOpenAlways");
    QTRY_VERIFY(item("customPoiOpenAlways")->property("checked").toBool());
    auto *group = item("customPoiConditionGroup");
    QVERIFY(group && group->isVisible());
    const auto groups = group->property("model").toList();
    const auto wanted = std::find_if(groups.cbegin(), groups.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("key")).toString() == QStringLiteral("wheelchair_accessibility");
    });
    QVERIFY(wanted != groups.cend());
    QVERIFY(group->setProperty("currentIndex", int(wanted - groups.cbegin())));
    QTRY_VERIFY(item("customPoiCondition-wheelchair_yes") && item("customPoiCondition-wheelchair_yes")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap("customPoiCondition-wheelchair_yes");
    QTRY_VERIFY(item("customPoiCondition-wheelchair_yes")->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-conditions.png"));
    tap("confirmCustomPoiConditions");
    QTRY_VERIFY(!item("customPoiOpenAlways") || !item("customPoiOpenAlways")->isVisible());
    tap("saveCustomPoiFilter");
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    const auto conditions = map->search()->customFilter(id).value(QStringLiteral("conditions")).toMap();
    QVERIFY(conditions.value(QStringLiteral("openAlways")).toBool());
    QCOMPARE(conditions.value(QStringLiteral("attributes")).toMap().value(QStringLiteral("wheelchair_accessibility")).toStringList(),
             QStringList{QStringLiteral("wheelchair_yes")});
    QCOMPARE(map->search()->rowCount(), 0);
    tap("clearPoiCategory");
    QTRY_VERIFY(item("editCustomPoiFilter-user_beer_gardens") && item("editCustomPoiFilter-user_beer_gardens")->isVisible());
    tap("editCustomPoiFilter-user_beer_gardens");
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    QVERIFY(item("customPoiNameConstraint")->setProperty("text", QStringLiteral("No such Biergarten")));
    tap("saveCustomPoiFilter");
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    QCOMPARE(map->search()->rowCount(), 0);
    tap("clearPoiCategory");
    QTRY_VERIFY(item("removeCustomPoiFilter-user_beer_gardens") && item("removeCustomPoiFilter-user_beer_gardens")->isVisible());
    tap("removeCustomPoiFilter-user_beer_gardens");
    QTRY_VERIFY(item("confirmRemoveCustomPoiFilter") && item("confirmRemoveCustomPoiFilter")->isVisible());
    tap("confirmRemoveCustomPoiFilter");
    QTRY_VERIFY(map->search()->customFilter(id).isEmpty());

    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto *searchPage = item("searchPage");
    QVERIFY(searchPage && QMetaObject::invokeMethod(searchPage, "closeRequested"));
    QTRY_VERIFY(!item("searchPage") || !item("searchPage")->isVisible());
    const QList<QUrl> parisMaps{testMap(), eiffel};
    map->restoreMaps(parisMaps, {2.2945, 48.8584}, 16);
    QTRY_COMPARE(map->openedMaps(), parisMaps);
    QTRY_VERIFY(QLineF(map->center(), QPointF(2.2945, 48.8584)).length() < 0.001);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("searchPage") && item("searchPage")->isVisible());
    tap("searchCategories");
    const auto eiffelFilter = map->search()->saveCustomFilter({}, QStringLiteral("Eiffel lookup"), {},
        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    QVERIFY(!eiffelFilter.isEmpty());
    QTRY_VERIFY(item("editCustomPoiFilter-user_eiffel_lookup") && item("editCustomPoiFilter-user_eiffel_lookup")->isVisible());
    tap("editCustomPoiFilter-user_eiffel_lookup");
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    tap("customPoiNameConstraint");
    for (const auto key : {Qt::Key_T, Qt::Key_O, Qt::Key_U, Qt::Key_R, Qt::Key_I, Qt::Key_S, Qt::Key_T, Qt::Key_Space})
        QTest::keyClick(window, key);
    QTest::keyClick(window, Qt::Key_A);
    for (const auto key : {Qt::Key_T, Qt::Key_T, Qt::Key_R, Qt::Key_A, Qt::Key_C, Qt::Key_T, Qt::Key_I,
                           Qt::Key_O, Qt::Key_N, Qt::Key_Space})
        QTest::keyClick(window, key);
    QTest::keyClick(window, Qt::Key_Q);
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_3})
        QTest::keyClick(window, key);
    QCOMPARE(item("customPoiNameConstraint")->property("text").toString(), QStringLiteral("tourist attraction q243"));
    tap("saveCustomPoiFilter");
    QTRY_COMPARE(map->search()->category(), eiffelFilter);
    QTRY_VERIFY(!map->search()->busy());
    bool foundTower = false;
    for (int row = 0; row < map->search()->rowCount(); ++row)
        foundTower |= map->search()->osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QVERIFY(foundTower);
    saveScreenshot(window, QStringLiteral("phone-custom-poi-type-prefix-result.png"));
}

void MapViewTest::rejectsReentrantSearchHistoryWrites()
{
    const QTemporaryDir directory;
    for (const bool before : {true, false}) {
        const auto path = directory.filePath(before ? "before.json" : "after.json");
        SearchHistory history(path);
        bool attempted = false;
        bool nested = false;
        const auto callback = [&] {
            if (attempted)
                return;
            attempted = true;
            nested = history.record(QStringLiteral("Nested"), {}, {10, 20});
        };
        if (before)
            connect(&history, &QAbstractItemModel::modelAboutToBeReset, &history, callback, Qt::DirectConnection);
        else
            connect(&history, &QAbstractItemModel::modelReset, &history, callback, Qt::DirectConnection);
        QVERIFY(history.record(QStringLiteral("Outer"), {}, {24, 56}));
        QVERIFY(attempted);
        SearchHistory reopened(path);
        QCOMPARE(history.backupEntries(), reopened.backupEntries());
        QVERIFY(!nested);
        QVERIFY(history.record(QStringLiteral("Later"), {}, {11, 21}));
        SearchHistory later(path);
        QCOMPARE(history.backupEntries(), later.backupEntries());
        QCOMPARE(history.count(), 2);
    }
}

void MapViewTest::storesSearchHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    {
        const auto corruptPath = directory.filePath(QStringLiteral("invalid-frequency.json"));
        const QByteArray original = R"([{"title":"Test","latitude":5,"longitude":6,"lastAccessed":1000,"frequency":[1,2,"bad",4,5,6]}])";
        QFile corrupt(corruptPath);
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        QCOMPARE(corrupt.write(original), qint64(original.size()));
        corrupt.close();
        SearchHistory history(corruptPath);
        QVERIFY(!history.error().isEmpty());
        QVERIFY(!history.record(QStringLiteral("New"), {}, {6, 5}));
        QVERIFY(!history.clear());
        QVERIFY(corrupt.open(QIODevice::ReadOnly));
        QCOMPARE(corrupt.readAll(), original);
    }
    {
        const auto identityPath = directory.filePath(QStringLiteral("identity.json"));
        SearchHistory identity(identityPath);
        const QJsonObject imported{{"latitude", 5.0}, {"longitude", 6.0},
            {"pointDescription", "location#Station"}, {"displayName", "Station"},
            {"lastAccessedTime", 1000}, {"source", "SEARCH"}, {"objectType", "POI"},
            {"poiCategoryKey", "transport"}, {"address", "Old address"}};
        QVERIFY(identity.importBackup(QJsonArray{imported}));
        QVERIFY(identity.record(QStringLiteral("Station"), QStringLiteral("New address"), {6, 5}));
        QCOMPARE(identity.count(), 1);
        auto saved = identity.backupEntries().first().toObject();
        QCOMPARE(saved.value("poiCategoryKey").toString(), QStringLiteral("transport"));
        QCOMPARE(saved.value("address").toString(), QStringLiteral("New address"));
        QVERIFY(identity.record(QStringLiteral("Station"), {}, {6, 5}));
        QCOMPARE(identity.count(), 1);
        SearchHistory reopened(identityPath);
        saved = reopened.backupEntries().first().toObject();
        QCOMPARE(saved.value("address").toString(), QStringLiteral("New address"));
        QCOMPARE(saved.value("poiCategoryKey").toString(), QStringLiteral("transport"));
        QVERIFY(reopened.record(QStringLiteral("Station"), {}, {7, 5}));
        QCOMPARE(reopened.count(), 2);
    }
    const auto path = directory.filePath(QStringLiteral("search-history.json"));
    {
        const auto matchingPath = directory.filePath(QStringLiteral("collation-history.json"));
        SearchHistory history(matchingPath);
        QVERIFY(history.record(QStringLiteral("Café de l'Église"), {}, {24, 56}));
        QVERIFY(history.record(QStringLiteral("North-West station"), {}, {25, 56}));
        QVERIFY(history.record(QStringLiteral("Москва"), {}, {26, 56}));
        QVERIFY(!history.record(QStringLiteral("Invalid"), {}, {181, 0}));
        SearchHistory reloadedMatching(matchingPath);
        QCOMPARE(reloadedMatching.matching(QStringLiteral("cafe")).size(), 1);
        QCOMPARE(reloadedMatching.matching(QStringLiteral("МОСК")).size(), 1);
        QVERIFY(reloadedMatching.matching(QStringLiteral("осква")).isEmpty());
        QCOMPARE(reloadedMatching.matching(QStringLiteral("northwest")).size(), 1);
        QCOMPARE(reloadedMatching.matching(QStringLiteral("west")).size(), 1);
        QVERIFY(reloadedMatching.matching(QStringLiteral("orth")).isEmpty());
        QCOMPARE(reloadedMatching.matching(QStringLiteral("cafe, de")).size(), 1);
        QCOMPARE(reloadedMatching.matching(QStringLiteral("caf")).size(), 1);
        QVERIFY(reloadedMatching.matching(QStringLiteral("caf ")).isEmpty());
        QCOMPARE(reloadedMatching.count(), 3);
    }
    const QPointF first(24.1, 56.95);
    const QPointF second(13.738, 51.049);
    {
        SearchHistory history(path);
        QCOMPARE(history.rowCount(), 0);
        QVERIFY(!history.record(QStringLiteral("Bad coordinate"), {}, {181, 0}));
        QVERIFY(history.record(QStringLiteral("First"), QStringLiteral("Address"), first));
        QVERIFY(history.record(QStringLiteral("Second"), QStringLiteral("Coordinates"), second));
        QVERIFY(history.record(QStringLiteral("First"), QStringLiteral("Address"), first));
        QCOMPARE(history.rowCount(), 2);
        const auto titleRole = history.roleNames().key("placeTitle");
        QCOMPARE(history.data(history.index(0), titleRole).toString(), QStringLiteral("First"));
        QCOMPARE(history.matching(QStringLiteral("fir")).size(), 1);
        QCOMPARE(history.matching(QStringLiteral("z")).size(), 2);
        QVERIFY(history.matching(QStringLiteral("zz")).isEmpty());
        QCOMPARE(history.matching(QStringLiteral("FIR")).constFirst().toMap().value(QStringLiteral("location")).toPointF(), first);
        QVERIFY(history.matching(QStringLiteral("irs")).isEmpty());
        QVERIFY(history.matching(QStringLiteral(" ")).isEmpty());
        QVERIFY(history.record(QStringLiteral("First avenue"), {}, second));
        QVERIFY(history.record(QStringLiteral("First square"), QStringLiteral("Address"), first));
        const auto matches = history.matching(QStringLiteral("first"));
        QCOMPARE(matches.size(), 3);
        QCOMPARE(matches.first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("First"));
        int avenueRow = -1;
        for (int row = 0; row < history.rowCount(); ++row)
            if (history.data(history.index(row), titleRole).toString() == QStringLiteral("First avenue"))
                avenueRow = row;
        QVERIFY(history.remove(avenueRow));
        int squareRow = -1;
        for (int row = 0; row < history.rowCount(); ++row)
            if (history.data(history.index(row), titleRole).toString() == QStringLiteral("First square"))
                squareRow = row;
        QVERIFY(history.remove(squareRow));
    }

    SearchHistory restored(path);
    QCOMPARE(restored.rowCount(), 2);
    const auto locationRole = restored.roleNames().key("placeLocation");
    QCOMPARE(restored.data(restored.index(0), locationRole).toPointF(), first);
    QVERIFY(restored.remove(0));
    SearchHistory afterRemoval(path);
    QCOMPARE(afterRemoval.rowCount(), 1);
    QCOMPARE(afterRemoval.data(afterRemoval.index(0), locationRole).toPointF(), second);

    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    SearchHistory withSettings(path, &settings);
    QVERIFY(withSettings.enabled());
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    SearchHistory navigation(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(navigation.record(QStringLiteral("Second destination"), {}, first));
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).size(), 2);
    auto combined = withSettings.combinedHistory(&navigation);
    QCOMPARE(combined.size(), 2);
    const auto navigationRow = std::find_if(combined.cbegin(), combined.cend(), [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("historyNavigation")).toBool();
    });
    QVERIFY(navigationRow != combined.cend());
    QCOMPARE(navigationRow->toMap().value(QStringLiteral("historySourceRow")).toInt(), 0);
    QCOMPARE(navigationRow->toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Second destination"));
    QVERIFY(navigation.record(QStringLiteral("Second"), {}, second));
    combined = withSettings.combinedHistory(&navigation);
    QCOMPARE(combined.size(), 3);
    const auto sourceMatches = withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation);
    const auto navMatch = std::find_if(sourceMatches.cbegin(), sourceMatches.cend(), [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("historyNavigation")).toBool()
            && row.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Second");
    });
    QVERIFY(navMatch != sourceMatches.cend());
    const QString navToken = navMatch->toMap().value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!navToken.isEmpty());
    const auto searchBeforeAccess = withSettings.backupEntries();
    const auto navBeforeAccess = navigation.backupEntries();
    QVERIFY(!withSettings.accessEntry(navToken));
    QCOMPARE(withSettings.backupEntries(), searchBeforeAccess);
    QVERIFY(navigation.accessEntry(navToken));
    QCOMPARE(withSettings.backupEntries(), searchBeforeAccess);
    QVERIFY(navigation.backupEntries() != navBeforeAccess);
    SearchHistory navigationAfterAccess(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterAccess.backupEntries(), navigation.backupEntries());
    combined = withSettings.combinedHistory(&navigation);
    int sameNameCount = 0;
    for (const auto &row : std::as_const(combined)) {
        const auto entry = row.toMap();
        if (entry.value(QStringLiteral("placeTitle")).toString() == QStringLiteral("Second")) {
            ++sameNameCount;
            auto *source = entry.value(QStringLiteral("historyNavigation")).toBool() ? &navigation : &withSettings;
            const auto sourceIndex = source->index(entry.value(QStringLiteral("historySourceRow")).toInt());
            QCOMPARE(source->data(sourceIndex, source->roleNames().key("placeTitle")).toString(),
                     QStringLiteral("Second"));
        }
    }
    QCOMPARE(sameNameCount, 2);
    const auto duplicate = std::find_if(combined.cbegin(), combined.cend(), [](const QVariant &row) {
        const auto item = row.toMap();
        return item.value(QStringLiteral("historyNavigation")).toBool()
            && item.value(QStringLiteral("placeTitle")).toString() == QStringLiteral("Second");
    });
    QVERIFY(duplicate != combined.cend());
    QVERIFY(navigation.remove(duplicate->toMap().value(QStringLiteral("historySourceRow")).toInt()));
    QCOMPARE(withSettings.count(), 1);
    SearchHistory navigationAfterRemoval(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterRemoval.count(), 1);
    // Each store saves separately. A failed navigation write must not remove
    // that entry or alter the already committed search-store deletion.
    QVERIFY(QFile::rename(navigationPath, navigationPath + QStringLiteral(".blocked")));
    QVERIFY(QDir().mkdir(navigationPath));
    QVERIFY(withSettings.removeSelected({0}));
    QVERIFY(!navigation.removeSelected({0}));
    QCOMPARE(withSettings.count(), 0);
    QCOMPARE(navigation.count(), 1);
    QVERIFY(!navigation.error().isEmpty());
    SearchHistory searchAfterRemoval(path, &settings);
    QCOMPARE(searchAfterRemoval.count(), 0);
    QVERIFY(QDir().rmdir(navigationPath));
    QVERIFY(QFile::rename(navigationPath + QStringLiteral(".blocked"), navigationPath));
    QVERIFY(navigation.removeSelected({0}));
    QVERIFY(navigation.error().isEmpty());
    SearchHistory navigationAfterRetry(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterRetry.count(), 0);
    QVERIFY(navigation.record(QStringLiteral("Second destination"), {}, first));
    QVERIFY(withSettings.record(QStringLiteral("Second"), QStringLiteral("Coordinates"), second));
    withSettings.setEnabled(false);
    QVERIFY(withSettings.matching(QStringLiteral("second")).isEmpty());
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).size(), 1);
    QCOMPARE(withSettings.combinedHistory(&navigation).size(), 1);
    navigation.setEnabled(false);
    QVERIFY(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).isEmpty());
    QVERIFY(withSettings.combinedHistory(&navigation).isEmpty());
    SearchHistory navigationRestored(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(!navigationRestored.enabled());
    QCOMPARE(navigationRestored.count(), 1);
    navigationRestored.setEnabled(true);
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigationRestored).size(), 1);
    QVERIFY(QFile::rename(navigationPath, navigationPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(navigationPath));
    QVERIFY(!navigationRestored.record(QStringLiteral("Second failed"), {}, second));
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigationRestored).size(), 1);
    QVERIFY(QDir().rmdir(navigationPath));
    QVERIFY(QFile::rename(navigationPath + QStringLiteral(".saved"), navigationPath));
    QVERIFY(withSettings.record(QStringLiteral("Ignored"), {}, first));
    QCOMPARE(withSettings.count(), 1);
    SearchHistory disabled(path, &settings);
    QVERIFY(!disabled.enabled());
    QVERIFY(QFile::rename(path, path + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(path));
    QVERIFY(!disabled.clear());
    QCOMPARE(disabled.count(), 1);
    QVERIFY(!disabled.error().isEmpty());
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(path + QStringLiteral(".saved"), path));
    QVERIFY(disabled.clear());
    QCOMPARE(disabled.count(), 0);
    QVERIFY(disabled.error().isEmpty());
    SearchHistory afterClear(path, &settings);
    QCOMPARE(afterClear.count(), 0);
    QVERIFY(!afterClear.enabled());

    SearchHistory recentSearch(directory.filePath(QStringLiteral("recent-search.json")));
    SearchHistory recentNavigation(directory.filePath(QStringLiteral("recent-navigation.json")), nullptr, nullptr,
                                   SearchHistory::Source::Navigation);
    const QJsonObject older{{"latitude", 51.0}, {"longitude", 13.0},
                            {"pointDescription", "location#Older"},
                            {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    const QJsonObject newer{{"latitude", 51.0}, {"longitude", 13.0},
                            {"pointDescription", "location#Newer"},
                            {"lastAccessedTime", qint64(1700000001000)}, {"source", "NAVIGATION"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{older}));
    QVERIFY(recentNavigation.importBackup(QJsonArray{newer}));
    const auto ordered = recentSearch.combinedHistory(&recentNavigation);
    QCOMPARE(ordered.size(), 2);
    QCOMPARE(ordered.at(0).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Newer"));
    QCOMPARE(ordered.at(1).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Older"));
    // The History tab is chronological, while query suggestions use Android's
    // frequency-sensitive rank across both sources.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonObject frequent{{"latitude", 51.0}, {"longitude", 13.0},
                         {"pointDescription", "location#Shared frequent"},
                         {"lastAccessedTime", now - 60'000}, {"source", "SEARCH"},
                         {"intervals", "5,60,1440,7200,14400,43200"},
                         {"intervalValues", "10000,10000,10000,10000,10000,10000"}};
    QJsonObject recent{{"latitude", 51.0}, {"longitude", 14.0},
                       {"pointDescription", "location#Shared recent"},
                       {"lastAccessedTime", now - 30'000}, {"source", "NAVIGATION"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{frequent}));
    QVERIFY(recentNavigation.importBackup(QJsonArray{recent}));
    const auto chronological = recentSearch.combinedHistory(&recentNavigation);
    QCOMPARE(chronological.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
    const auto ranked = recentSearch.matchingWithNavigation(QStringLiteral("shared"), &recentNavigation);
    QCOMPARE(ranked.size(), 2);
    QCOMPARE(ranked.at(0).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Shared frequent"));
    QCOMPARE(ranked.at(1).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Shared recent"));
    const auto filtered = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("  HaReD Fr  "));
    QCOMPARE(filtered.size(), 1);
    QCOMPARE(filtered.first().toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared frequent"));
    QVERIFY(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("not present")).isEmpty());
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("  ")).size(), 4);
    QCOMPARE(filtered.first().toMap().value(QStringLiteral("historySection")).toString(),
             QDateTime::fromMSecsSinceEpoch(now - 60'000).date() == QDate::currentDate()
                 ? SearchHistory::tr("Today") : SearchHistory::tr("Yesterday"));
    // Android uses the standalone month form (LLLL) and capitalizes its first
    // letter, including for future dates rather than grouping them as last week.
    SearchHistory monthHistory(directory.filePath(QStringLiteral("month-history.json")));
    const QDate futureDate(QDate::currentDate().year() + 1, 3, 15);
    const QJsonObject future{{"latitude", 51.0}, {"longitude", 18.0},
                             {"pointDescription", "location#Future"},
                             {"lastAccessedTime", QDateTime(futureDate, QTime(12, 0)).toMSecsSinceEpoch()},
                             {"source", "SEARCH"}};
    QVERIFY(monthHistory.importBackup(QJsonArray{future}));
    const QLocale previousLocale;
    QLocale::setDefault(QLocale(QLocale::Polish, QLocale::Poland));
    const auto monthRows = monthHistory.combinedHistory(nullptr);
    QLocale::setDefault(previousLocale);
    QCOMPARE(monthRows.size(), 1);
    QCOMPARE(monthRows.first().toMap().value(QStringLiteral("historySection")).toString(),
             QStringLiteral("Marzec ") + QString::number(futureDate.year()));
    const auto byDistance = recentSearch.historyByDistance(&recentNavigation, QStringLiteral("shared"),
                                                            QGeoCoordinate(51.0, 13.0));
    QCOMPARE(byDistance.size(), 2);
    QCOMPARE(byDistance.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared frequent"));
    QCOMPARE(byDistance.at(1).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
    QVERIFY(byDistance.at(0).toMap().value(QStringLiteral("historySection")).toString().isEmpty());
    const auto noOrigin = recentSearch.historyByDistance(&recentNavigation, QStringLiteral("shared"),
                                                         QGeoCoordinate());
    QCOMPARE(noOrigin.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
    QJsonObject typed{{"latitude", 51.0}, {"longitude", 15.0},
                       {"pointDescription", "poi.Coffee shop#Espresso"},
                       {"poiCategoryKey", "sustenance"}, {"poiSubtypeKey", "cafe"},
                      {"address", "Market square"},
                      {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{typed}));
    const auto typedRows = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("Espresso"));
    QCOMPARE(typedRows.size(), 1);
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPoiCategoryKey")).toString(),
             QStringLiteral("sustenance"));
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPoiSubtypeKey")).toString(),
             QStringLiteral("cafe"));
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPointType")).toString(), QStringLiteral("poi"));
    const auto recordedPath = directory.filePath(QStringLiteral("recorded-poi.json"));
    SearchHistory recordedPoi(recordedPath);
    constexpr qint64 rawId = 9007199254740993;
    QVERIFY(recordedPoi.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Coffee shop"), QPointF(15.0, 51.0),
                                   {{QStringLiteral("poiCategoryKey"), QStringLiteral("sustenance")},
                                    {QStringLiteral("poiSubtypeKey"), QStringLiteral("cafe")},
                                    {QStringLiteral("alternateName"), QStringLiteral("Kaffee")},
                                    {QStringLiteral("osmId"), QString::number(rawId)}}));
    SearchHistory reloadedPoi(recordedPath);
    const auto persistedPoi = reloadedPoi.backupEntries().first().toObject();
    QCOMPARE(persistedPoi.value(QStringLiteral("pointDescription")).toString(), QStringLiteral("poi#Cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("objectType")).toString(), QStringLiteral("POI"));
    QCOMPARE(persistedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(persistedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Kaffee"));
    QCOMPARE(persistedPoi.value(QStringLiteral("displayName")).toString(), QStringLiteral("Cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("osmId")).toInteger(), rawId);
    const auto reopenedRows = reloadedPoi.filteredHistory(nullptr, QStringLiteral("Cafe"));
    QCOMPARE(reopenedRows.size(), 1);
    const auto reopenedRow = reopenedRows.first().toMap();
    MapSearch categorySearch;
    const auto categoryKey = categorySearch.historyPoiCategory(
        reopenedRow.value(QStringLiteral("historyPoiCategoryKey")).toString(),
        reopenedRow.value(QStringLiteral("historyPoiSubtypeKey")).toString());
    QCOMPARE(categoryKey, QStringLiteral("sustenance"));
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Food"));
    class GermanCategoryTranslator final : public QTranslator {
    public:
        QString translate(const char *context, const char *sourceText, const char *,
                          int) const override
        {
            return QByteArray(context) == "HistoryPoiCategory" && QByteArray(sourceText) == "Food"
                ? QStringLiteral("Gastronomie") : QString();
        }
    } germanTranslator;
    QVERIFY(QCoreApplication::installTranslator(&germanTranslator));
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Gastronomie"));
    QCoreApplication::removeTranslator(&germanTranslator);
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Food"));
    QVERIFY(reloadedPoi.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Coffee shop"), QPointF(16.0, 52.0),
                                  {{QStringLiteral("poiCategoryKey"), QStringLiteral("sustenance")},
                                   {QStringLiteral("poiSubtypeKey"), QStringLiteral("cafe")},
                                   {QStringLiteral("alternateName"), QStringLiteral("Café")},
                                   {QStringLiteral("osmId"), QString::number(rawId)},
                                   {QStringLiteral("openingHours"), QStringLiteral("24/7")}}));
    QCOMPARE(reloadedPoi.count(), 1);
    QCOMPARE(reloadedPoi.backupEntries().first().toObject().value(QStringLiteral("longitude")).toDouble(), 16.0);
    QVERIFY(reloadedPoi.recordPoi(QStringLiteral("Cafe"), {}, QPointF(16.0, 52.0), {}));
    SearchHistory metadataRetained(recordedPath);
    const auto retainedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(retainedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(retainedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("cafe"));
    QCOMPARE(retainedPoi.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Café"));
    QCOMPARE(retainedPoi.value(QStringLiteral("typeName")).toString(), QStringLiteral("Coffee shop"));
    QCOMPARE(retainedPoi.value(QStringLiteral("address")).toString(), QStringLiteral("Coffee shop"));
    QCOMPARE(retainedPoi.value(QStringLiteral("osmId")).toInteger(), rawId);
    QCOMPARE(retainedPoi.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
    QVERIFY(metadataRetained.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Bakery"), QPointF(16.0, 52.0),
                                       {{QStringLiteral("poiSubtypeKey"), QStringLiteral("bakery")}}));
    const auto updatedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(updatedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(updatedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("bakery"));
    QCOMPARE(updatedPoi.value(QStringLiteral("typeName")).toString(), QStringLiteral("Bakery"));
    QVERIFY(metadataRetained.recordPoi(QStringLiteral("Cafe"), {}, QPointF(17.0, 53.0), {}));
    QCOMPARE(metadataRetained.count(), 1);
    const auto movedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(movedPoi.value(QStringLiteral("longitude")).toDouble(), 17.0);
    QVERIFY(movedPoi.value(QStringLiteral("alternateName")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("poiCategoryKey")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("poiSubtypeKey")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("typeName")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("address")).toString().isEmpty());
    QVERIFY(!movedPoi.contains(QStringLiteral("osmId")));
    QVERIFY(!movedPoi.contains(QStringLiteral("openingHours")));
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("FEE SHOP")).size(), 1);
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("ket squ")).size(), 1);
    QJsonObject storedType{{"latitude", 51.0}, {"longitude", 17.0},
                           {"pointDescription", "location#Example"},
                           {"typeName", "Historic landmark"}, {"alternateName", "Ancient Citadel"},
                           {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{storedType}));
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("TORIC LAND")).size(), 1);
    {
        SearchHistory reloaded(directory.filePath(QStringLiteral("recent-search.json")));
        const auto alternateRows = reloaded.filteredHistory(nullptr, QStringLiteral("CIENT CITA"));
        QCOMPARE(alternateRows.size(), 1);
        QCOMPARE(alternateRows.first().toMap().value(QStringLiteral("historyAlternateName")).toString(),
                 QStringLiteral("Ancient Citadel"));
        QVERIFY(reloaded.filteredHistory(nullptr, QStringLiteral("unknown citadel")).isEmpty());
    }
    {
        SearchHistory addresses(directory.filePath(QStringLiteral("history-resolved-address.json")));
        const QStringList addressTypes{QStringLiteral("CITY"), QStringLiteral("VILLAGE"),
                                       QStringLiteral("BOUNDARY"), QStringLiteral("POSTCODE"),
                                       QStringLiteral("STREET"), QStringLiteral("HOUSE"),
                                       QStringLiteral("STREET_INTERSECTION")};
        for (const auto &type : addressTypes) {
            const QJsonObject entry{{"latitude", 51.0}, {"longitude", 17.0},
                                    {"pointDescription", QStringLiteral("location#") + type},
                                    {"objectType", type}, {"lastAccessedTime", now}, {"source", "SEARCH"}};
            QVERIFY(addresses.importBackup(QJsonArray{entry}));
            const auto rows = addresses.filteredHistory(nullptr, type);
            const auto found = std::find_if(rows.cbegin(), rows.cend(), [&type](const QVariant &row) {
                return row.toMap().value(QStringLiteral("placeTitle")).toString() == type;
            });
            QVERIFY(found != rows.cend());
            QVERIFY(found->toMap().value(QStringLiteral("historyResolvedAddress")).toBool());
        }
        const QJsonObject overridden{{"latitude", 51.0}, {"longitude", 17.0},
                                     {"pointDescription", "poi_type#category_name"}, {"objectType", "CITY"},
                                     {"lastAccessedTime", now}, {"source", "SEARCH"}};
        QVERIFY(addresses.importBackup(QJsonArray{overridden}));
        const auto rows = addresses.filteredHistory(nullptr, QStringLiteral("category_name"));
        QCOMPARE(rows.size(), 1);
        QVERIFY(!rows.first().toMap().value(QStringLiteral("historyResolvedAddress")).toBool());
    }
    QJsonObject filter{{"latitude", 51.0}, {"longitude", 16.0},
                       {"pointDescription", "custom_poi_filter#Cafes"},
                       {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{filter}));
    const auto filterRows = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("cafes"));
    QCOMPARE(filterRows.size(), 1);
    QVERIFY(filterRows.first().toMap().value(QStringLiteral("historyRequiresSource")).toBool());
    const auto sourceLast = recentSearch.historyByDistance(&recentNavigation, {}, QGeoCoordinate(51.0, 16.0));
    QCOMPARE(sourceLast.last().toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Cafes"));
    const auto filterMatches = recentSearch.matchingWithNavigation(QStringLiteral("cafes"), &recentNavigation);
    QCOMPARE(filterMatches.size(), 1);
    QVERIFY(filterMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());

    // A GPX history row uses the track analysis start, not its stored history
    // coordinate; missing files and other source-backed entries sort last.
    const auto gpxPath = directory.filePath(QStringLiteral("history-start.gpx"));
    QFile gpx(gpxPath);
    QVERIFY(gpx.open(QIODevice::WriteOnly));
    QVERIFY(gpx.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/><trkpt lat=\"51.1\" lon=\"16.1\"/></trkseg></trk></gpx>") > 0);
    gpx.close();
    Tracks historyTracks(directory.path());
    SearchHistory gpxHistory(directory.filePath(QStringLiteral("gpx-history.json")));
    const QJsonObject gpxEntry{{"latitude", 51.0}, {"longitude", 1.0},
        {"pointDescription", "gpx_file#history-start.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", now}, {"source", "SEARCH"}};
    const QJsonObject nearbyEntry{{"latitude", 51.0}, {"longitude", 15.0},
        {"pointDescription", "location#Other"}, {"lastAccessedTime", now - 1}, {"source", "SEARCH"}};
    QVERIFY(gpxHistory.importBackup(QJsonArray{gpxEntry, nearbyEntry}));
    auto sortedTracks = gpxHistory.historyByDistance(nullptr, {}, QGeoCoordinate(51.0, 16.0), &historyTracks);
    QCOMPARE(sortedTracks.first().toMap().value(QStringLiteral("historyTrackFile")).toString(),
             QStringLiteral("history-start.gpx"));
    QVERIFY(QFile::remove(gpxPath));
    sortedTracks = gpxHistory.historyByDistance(nullptr, {}, QGeoCoordinate(51.0, 16.0), &historyTracks);
    QCOMPARE(sortedTracks.last().toMap().value(QStringLiteral("historyTrackFile")).toString(),
             QStringLiteral("history-start.gpx"));

    // Android analyses a lone segment only when it has at least two points;
    // two nonempty segments instead create a general segment, even if each
    // contains only one point.
    const auto singlePath = directory.filePath(QStringLiteral("history-single.gpx"));
    QFile single(singlePath);
    QVERIFY(single.open(QIODevice::WriteOnly));
    QVERIFY(single.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/></trkseg></trk></gpx>") > 0);
    single.close();
    const auto multiPath = directory.filePath(QStringLiteral("history-multi.gpx"));
    QFile multi(multiPath);
    QVERIFY(multi.open(QIODevice::WriteOnly));
    QVERIFY(multi.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/></trkseg><trkseg><trkpt lat=\"52\" lon=\"17\"/></trkseg></trk></gpx>") > 0);
    multi.close();
    Tracks edgeTracks(directory.path());
    QVERIFY(!edgeTracks.historyStartForFile(QStringLiteral("history-single.gpx")).isValid());
    QCOMPARE(edgeTracks.historyStartForFile(QStringLiteral("history-multi.gpx")), QGeoCoordinate(51.0, 16.0));

    SearchHistory batch(directory.filePath(QStringLiteral("batch.json")));
    QVERIFY(batch.record(QStringLiteral("A"), {}, first));
    QVERIFY(batch.record(QStringLiteral("B"), {}, second));
    QVERIFY(batch.record(QStringLiteral("C"), {}, {10, 20}));
    QVERIFY(!batch.removeSelected({}));
    QVERIFY(!batch.removeSelected({0, 0}));
    QVERIFY(!batch.removeSelected({0, 9}));
    QCOMPARE(batch.count(), 3);
    const auto batchPath = directory.filePath(QStringLiteral("batch.json"));
    QVERIFY(QFile::rename(batchPath, batchPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(batchPath));
    QVERIFY(!batch.removeSelected({0, 2}));
    QCOMPARE(batch.count(), 3);
    QVERIFY(!batch.error().isEmpty());
    QVERIFY(QDir().rmdir(batchPath));
    QVERIFY(QFile::rename(batchPath + QStringLiteral(".saved"), batchPath));
    QVERIFY(batch.removeSelected({0, 2}));
    QCOMPARE(batch.count(), 1);
    SearchHistory batchRestored(directory.filePath(QStringLiteral("batch.json")));
    QCOMPARE(batchRestored.count(), 1);
    const auto titleRole = batch.roleNames().key("placeTitle");
    QCOMPARE(batchRestored.data(batchRestored.index(0), titleRole).toString(),
             batch.data(batch.index(0), titleRole).toString());

    const auto importedPath = directory.filePath(QStringLiteral("imported.json"));
    SearchHistory imported(importedPath);
    const QJsonObject track{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Deleted.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"},
        {"relatedObjectName", "folder/Deleted.gpx"}, {"extra", "preserve"}};
    const QJsonObject download{{"latitude", 50.0}, {"longitude", 12.0},
        {"pointDescription", "location#Old map"}, {"objectType", "INDEX_ITEM"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    const QJsonObject favorite{{"latitude", 49.0}, {"longitude", 11.0},
        {"pointDescription", "favorite#Old favorite"}, {"objectType", "FAVORITE"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(imported.importBackup(QJsonArray{track, download, favorite}));
    QVERIFY(imported.record(QStringLiteral("Unrelated"), {}, first));
    SearchHistory reopened(importedPath);
    QCOMPARE(reopened.count(), 4);
    const auto importedMatches = reopened.matching(QStringLiteral("Deleted"));
    QCOMPARE(importedMatches.size(), 1);
    QVERIFY(importedMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());
    QVERIFY(reopened.matching(QStringLiteral("Old map")).first().toMap().value(QStringLiteral("requiresSource")).toBool());
    const auto favoriteMatches = reopened.matching(QStringLiteral("favorite"));
    QCOMPARE(favoriteMatches.size(), 1);
    QVERIFY(!favoriteMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());
    const auto exported = reopened.backupEntries();
    QJsonObject exportedTrack;
    for (const auto &entry : exported)
        if (entry.toObject().value("objectType").toString() == QLatin1String("GPX_TRACK"))
            exportedTrack = entry.toObject();
    QCOMPARE(exportedTrack.value("pointDescription"), track.value("pointDescription"));
    QCOMPARE(exportedTrack.value("relatedObjectName"), track.value("relatedObjectName"));
    QCOMPARE(exportedTrack.value("extra"), track.value("extra"));
    QVERIFY(QFile::rename(importedPath, importedPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(importedPath));
    QVERIFY(!reopened.remove(0));
    QCOMPARE(reopened.count(), 4);
    QVERIFY(QDir().rmdir(importedPath));
    QVERIFY(QFile::rename(importedPath + QStringLiteral(".saved"), importedPath));
    SearchHistory afterFailure(importedPath);
    QCOMPARE(afterFailure.count(), 4);
    QVERIFY(afterFailure.matching(QStringLiteral("Deleted")).first().toMap().value(QStringLiteral("requiresSource")).toBool());
}

void MapViewTest::accessesExactSearchHistoryEntry()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("history.json"));
    SearchHistory history(path);
    const auto previousAccess = QDateTime::currentMSecsSinceEpoch() - 60'000;
    const QJsonObject poi{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "poi#Same"}, {"objectType", "POI"},
        {"lastAccessedTime", previousAccess}, {"source", "SEARCH"}};
    QJsonObject favorite = poi;
    favorite.insert("pointDescription", "favorite#Same");
    favorite.insert("objectType", "FAVORITE");
    favorite.insert("extra", "preserve");
    QVERIFY(history.importBackup({poi, favorite}));

    const auto entries = history.filteredHistory(nullptr, QStringLiteral("Same"));
    QCOMPARE(entries.size(), 2);
    const auto chosen = std::find_if(entries.cbegin(), entries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("historyPointType")).toString() == QStringLiteral("favorite");
    });
    QVERIFY(chosen != entries.cend());
    const auto token = chosen->toMap().value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!token.isEmpty());
    const auto matches = history.matching(QStringLiteral("Same"));
    QCOMPARE(matches.size(), 2);
    QCOMPARE(std::count_if(matches.cbegin(), matches.cend(), [&token](const QVariant &match) {
        return match.toMap().value(QStringLiteral("historyEntryToken")).toString() == token;
    }), 1);

    const auto before = history.backupEntries();
    const auto savedPath = path + QStringLiteral(".saved");
    QVERIFY(QFile::rename(path, savedPath));
    QVERIFY(QDir().mkdir(path));
    QVERIFY(!history.accessEntry(token));
    QVERIFY(!history.error().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(savedPath, path));

    QVERIFY(history.accessEntry(token));
    QVERIFY(history.error().isEmpty());
    const auto after = history.backupEntries();
    QCOMPARE(after.size(), 2);
    for (const auto &value : after) {
        const auto entry = value.toObject();
        if (entry.value("objectType").toString() == QStringLiteral("FAVORITE")) {
            QCOMPARE(entry.value("extra").toString(), QStringLiteral("preserve"));
            QVERIFY(entry.value("lastAccessedTime").toInteger() > previousAccess);
            QVERIFY(entry.value("intervalValues").toString().section(u',', 5, 5).toDouble() > 1.0);
        } else {
            QCOMPARE(entry.value("objectType").toString(), QStringLiteral("POI"));
            QCOMPARE(entry.value("lastAccessedTime").toInteger(), previousAccess);
            const auto originalPoi = std::find_if(before.cbegin(), before.cend(), [](const QJsonValue &value) {
                return value.toObject().value("objectType").toString() == QStringLiteral("POI");
            });
            QVERIFY(originalPoi != before.cend());
            QCOMPARE(entry.value("intervalValues"), originalPoi->toObject().value("intervalValues"));
        }
    }
    SearchHistory reopened(path);
    QCOMPARE(reopened.backupEntries(), after);
    QVERIFY(!reopened.accessEntry(token));

    int favoriteRow = -1;
    const auto currentEntries = history.backupEntries();
    for (int row = 0; row < currentEntries.size(); ++row) {
        if (currentEntries.at(row).toObject().value("objectType").toString() == QStringLiteral("FAVORITE"))
            favoriteRow = row;
    }
    QVERIFY(favoriteRow >= 0);
    const auto poiEntry = std::find_if(after.cbegin(), after.cend(), [](const QJsonValue &value) {
        return value.toObject().value("objectType").toString() == QStringLiteral("POI");
    });
    QVERIFY(poiEntry != after.cend());
    const auto expectedPoi = *poiEntry;
    QVERIFY(history.remove(favoriteRow));
    QCOMPARE(history.count(), 1);
    QVERIFY(!history.accessEntry(token));
    QCOMPARE(history.backupEntries(), QJsonArray{expectedPoi});
}

void MapViewTest::reopensSearchHistoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation-history.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QVERIFY(navigation.record(QStringLiteral("NavigationOnly"), {}, {13, 51}));
    QFile trackFile(directory.filePath(QStringLiteral("Deleted.gpx")));
    QVERIFY(trackFile.open(QIODevice::WriteOnly));
    QVERIFY(trackFile.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test</name><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
    trackFile.close();
    Tracks tracks(directory.path());
    QCOMPARE(tracks.count(), 1);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                 {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QCOMPARE(window->width(), 390);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    map->search()->clearRecentCategories();

    const QJsonObject deletedTrack{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Deleted.gpx"}, {"objectType", "GPX_TRACK"},
        {"alternateName", "Old trail"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedTrack}));

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY2(item && item->isVisible(), qPrintable(name));
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto openSearch = [window] {
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab")));
        waitForLayers(window);
    };
    const auto selectHistory = [window, &tap] {
        auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearPlaceQuery"));
        QVERIFY(clear);
        if (clear->isVisible())
            tap(QStringLiteral("clearPlaceQuery"));
        auto *tab = sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab"));
        QTRY_VERIFY(tab && tab->isVisible());
        tap(QStringLiteral("searchHistoryTab"));
    };
    openSearch();
    auto *searchPage = window->findChild<QObject *>(QStringLiteral("searchPage"));
    QVERIFY(searchPage);
    QVariant resolvedCategory;
    const QVariant resolvedAddress = QVariantMap{{QStringLiteral("historyResolvedAddress"), true},
                                                 {QStringLiteral("historyPointType"), QStringLiteral("location")}};
    QVERIFY(QMetaObject::invokeMethod(searchPage, "historyCategoryName", Q_RETURN_ARG(QVariant, resolvedCategory),
                                      Q_ARG(QVariant, resolvedAddress)));
    QCOMPARE(resolvedCategory.toString(), QStringLiteral("Address"));
    const auto historyLabel = [searchPage](const QVariantMap &row) {
        QVariant result;
        if (!QMetaObject::invokeMethod(searchPage, "historyCategoryName", Q_RETURN_ARG(QVariant, result),
                                       Q_ARG(QVariant, row)))
            return QStringLiteral("<invoke failed>");
        return result.toString();
    };
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("sustenance")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Food"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("unknown_category")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Food"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("shop")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("poi")}}),
             QStringLiteral("Store"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("unknown_category")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("unknown_type")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Favorite"));
    selectHistory();
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    auto *historyList = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    tap(QStringLiteral("searchHistoryFilter"));
    for (const auto letter : {Qt::Key_O, Qt::Key_L, Qt::Key_D})
        QTest::keyClick(window, letter);
    QTRY_COMPARE(historyList->property("count").toInt(), 1);
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(historyList, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, 0)) && result && result->isVisible()
                && result->property("historyAlternateName").toString() == QStringLiteral("Old trail"));
    auto *alternateLabel = sceneItem(result, QStringLiteral("searchResultDetail"));
    QVERIFY(alternateLabel);
    saveScreenshot(window, QStringLiteral("phone-search-history-alternate-name.png"));
    QTRY_VERIFY(alternateLabel->isVisible());
    QVERIFY(alternateLabel->property("text").toString().contains(QStringLiteral("Old trail")));
    for (int i = 0; i < 3; ++i)
        QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_COMPARE(historyList->property("count").toInt(), 2);
    auto *sourceFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistorySourceFilter"));
    QVERIFY(sourceFilter && sourceFilter->isVisible());
    auto *sourcePopup = sourceFilter->property("popup").value<QObject *>();
    QVERIFY(sourcePopup);
    const auto selectSource = [&](int index) {
        tap(QStringLiteral("searchHistorySourceFilter"));
        // A visible popup can still be entering; Breeze does not accept
        // touches on its delegates until the opening transition finishes.
        QTRY_VERIFY(sourcePopup->property("opened").toBool());
        auto *choices = sourcePopup->property("contentItem").value<QQuickItem *>();
        QVERIFY(choices);
        auto *choice = sceneItem(choices, QStringLiteral("searchHistorySourceChoice-%1").arg(index));
        QTRY_VERIFY(choice && choice->isVisible());
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        const auto position = sceneCenter(choice);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_COMPARE(clicked.size(), 1);
        QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), index);
        QTRY_VERIFY(!sourcePopup->property("visible").toBool());
    };
    saveScreenshot(window, QStringLiteral("phone-search-history-source-filter.png"));
    selectSource(2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    selectSource(1);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    selectSource(0);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    auto *categoryFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistoryCategory"));
    QVERIFY(categoryFilter && categoryFilter->isVisible());
    const auto firstCategory = QStringLiteral("searchHistoryCategoryChoice-0");
    const auto secondCategory = QStringLiteral("searchHistoryCategoryChoice-1");
    const auto categoryChecked = [categoryFilter](const QString &name, bool expected) {
        const auto *button = sceneItem(categoryFilter, name);
        return button && button->property("checked").toBool() == expected;
    };
    QTRY_VERIFY(categoryChecked(firstCategory, false));
    QTRY_VERIFY(categoryChecked(secondCategory, false));
    // The source change recreates Flow delegates; wait for its layout before tapping.
    const auto categoriesLaidOut = [&] {
        auto *first = sceneItem(categoryFilter, firstCategory);
        auto *second = sceneItem(categoryFilter, secondCategory);
        if (!first || !second || !first->isVisible() || !second->isVisible()
            || first->width() <= 0 || first->height() <= 0
            || second->width() <= 0 || second->height() <= 0)
            return false;
        const auto firstBounds = first->mapRectToScene(first->boundingRect());
        const auto secondBounds = second->mapRectToScene(second->boundingRect());
        return !firstBounds.intersects(secondBounds);
    };
    QTRY_VERIFY(categoriesLaidOut());
    waitForLayers(window);
    tap(firstCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QTRY_VERIFY(categoryChecked(firstCategory, true));
    QTRY_VERIFY(categoryChecked(secondCategory, false));
    tap(secondCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QTRY_VERIFY(categoryChecked(firstCategory, true));
    QTRY_VERIFY(categoryChecked(secondCategory, true));
    saveScreenshot(window, QStringLiteral("phone-search-history-multiple-categories.png"));
    tap(firstCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QTRY_VERIFY(categoryChecked(firstCategory, false));
    QTRY_VERIFY(categoryChecked(secondCategory, true));
    tap(secondCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QTRY_VERIFY(categoryChecked(secondCategory, false));
 auto *sort = sceneItem(window->contentItem(), QStringLiteral("searchHistorySort"));
 QVERIFY(sort && sort->isVisible());
 auto *sortPopup = sort->property("popup").value<QObject *>();
 QVERIFY(sortPopup);
 tap(QStringLiteral("searchHistorySort"));
 QTRY_VERIFY(sortPopup->property("opened").toBool());
 auto *sortChoices = sortPopup->property("contentItem").value<QQuickItem *>();
 QVERIFY(sortChoices);
 auto *mapCenterChoice = sceneItem(sortChoices, QStringLiteral("searchHistorySortChoice-2"));
 QTRY_VERIFY(mapCenterChoice && mapCenterChoice->isVisible());
 const auto sortPosition = sceneCenter(mapCenterChoice);
 QTest::touchEvent(window, touch).press(0, sortPosition, window);
 QTest::touchEvent(window, touch).release(0, sortPosition, window);
 QTRY_COMPARE(sort->property("currentIndex").toInt(), 2);
 QTRY_VERIFY(!sortPopup->property("visible").toBool());
 saveScreenshot(window, QStringLiteral("phone-search-history-distance-sort.png"));
 history.setEnabled(false);
    QTRY_VERIFY(!sourceFilter->isEnabled());
    QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    history.setEnabled(true);
    QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    selectSource(0);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QVERIFY(navigation.clear());
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QVERIFY(navigation.record(QStringLiteral("NavigationOnly"), {}, {13, 51}));
    selectHistory();
    map->search()->setQuery(QStringLiteral("Z"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setCategory(QStringLiteral("sustenance"));
    QCOMPARE(map->search()->category(), QStringLiteral("sustenance"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setQuery(QStringLiteral("N"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setCategory({});
    map->search()->setQuery(QStringLiteral("NavigationOnly"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    navigation.setEnabled(false);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    navigation.setEnabled(true);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setQuery(QStringLiteral("Deleted"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("openTrackAnalysis")));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeTrackOverviewAction"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("Deleted.gpx"))));
    QCOMPARE(tracks.rowForFile(QStringLiteral("Deleted.gpx")), 0);
    QCOMPARE(tracks.existingRowForFile(QStringLiteral("Deleted.gpx")), -1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))
                && sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-track-history.png"));
    QCOMPARE(history.count(), 1);
    auto *notice = window->findChild<QObject *>(QStringLiteral("historySourceNotice"));
    QVERIFY(notice);
    QVERIFY(QMetaObject::invokeMethod(notice, "close"));
    const QJsonObject deletedDownload{{"latitude", 0.0}, {"longitude", 0.0},
        {"pointDescription", "location#MissingDownload"}, {"objectType", "INDEX_ITEM"},
        {"lastAccessedTime", qint64(1700000000001)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedDownload}));
    map->search()->setQuery(QStringLiteral("MissingDownload"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))
                && sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-download-history.png"));
    QCOMPARE(history.count(), 2);
    QVERIFY(QMetaObject::invokeMethod(notice, "close"));
    const QJsonObject deletedFavorite{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "favorite#MissingFavorite"}, {"objectType", "FAVORITE"},
        {"lastAccessedTime", qint64(1700000000002)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedFavorite}));
    map->search()->setQuery(QStringLiteral("MissingFavorite"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))
                && sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-favorite-history.png"));
    QCOMPARE(history.count(), 3);
    QVERIFY(history.clear());
    QVERIFY(navigation.clear());
    const QJsonObject savedPoi{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "poi#SavedCafe"}, {"objectType", "POI"},
        {"poiSubtypeKey", "cafe"}, {"openingHours", "24/7"},
        {"lastAccessedTime", qint64(1700000000002)}, {"source", "SEARCH"}};
    QJsonObject stalePoi = savedPoi;
    stalePoi.insert(QStringLiteral("pointDescription"), QStringLiteral("poi#StaleCafe"));
    stalePoi.insert(QStringLiteral("osmId"), qint64(987654321));
    QVERIFY(history.importBackup(QJsonArray{savedPoi, stalePoi}));
    SearchHistory reloadedPois(directory.filePath(QStringLiteral("search-history.json")));
    QCOMPARE(reloadedPois.count(), 2);
    for (const auto &row : reloadedPois.filteredHistory(nullptr, {})) {
        const auto details = row.toMap().value(QStringLiteral("historyPoiDetails")).toMap();
        QCOMPARE(details.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
        QVERIFY(!details.contains(QStringLiteral("id")));
    }
    waitForLayers(window);
    openSearch();
    selectHistory();
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    tap(QStringLiteral("searchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))
                && sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))->property("text").toString().contains(QStringLiteral("24/7")));
    QVERIFY(history.clear());
    waitForLayers(window);
    openSearch();
    map->search()->setQuery(QStringLiteral("56.95, 24.1"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    tap(QStringLiteral("searchResult"));
    QTRY_COMPARE(history.rowCount(), 1);
    waitForLayers(window);

    openSearch();
    QCOMPARE(map->search()->query(), QStringLiteral("56.95, 24.1"));
    selectHistory();
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    const auto matches = history.matching(QStringLiteral("56.95"));
    QCOMPARE(matches.size(), 1);
    const auto selected = matches.first().toMap();
    const auto token = selected.value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!token.isEmpty());
    const auto sameEntry = [&] {
        const auto current = history.matching(QStringLiteral("56.95"));
        return current.size() == 1
            && current.first().toMap().value(QStringLiteral("historyEntryToken")).toString() == token
            && current.first().toMap().value(QStringLiteral("title")) == selected.value(QStringLiteral("title"))
            && current.first().toMap().value(QStringLiteral("location")) == selected.value(QStringLiteral("location"));
    };
    const auto frequency = [&] {
        return history.backupEntries().first().toObject().value("intervalValues").toString()
            .section(u',', 0, 0).toDouble();
    };
    QVERIFY(sameEntry());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry"))->property("placeTitle").toString(),
             selected.value(QStringLiteral("title")).toString());
    const auto beforeHistorySelection = frequency();
    saveScreenshot(window, QStringLiteral("phone-search-history.png"));
    tap(QStringLiteral("searchHistoryEntry"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    QCOMPARE(history.rowCount(), 1);
    QTRY_VERIFY(frequency() > beforeHistorySelection);
    QVERIFY(sameEntry());
    auto *historyPanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(historyPanel);
    QVERIFY(historyPanel->property("historical").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))->isVisible());
    QCOMPARE(historyPanel->property("detail").toString(), history.data(history.index(0),
             history.roleNames().key("placeDetail")).toString());
    waitForLayers(window);
    tap(QStringLiteral("closePlace"));
    QTRY_VERIFY(!historyPanel->isVisible());

    openSearch();
    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    auto *matchingEntry = sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(matchingEntry->isVisible());
    QCOMPARE(matchingEntry->property("text").toString(), selected.value(QStringLiteral("title")).toString());
    QVERIFY(sameEntry());
    const auto beforeMatchingSelection = frequency();
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_COMPARE(history.rowCount(), 1);
    QTRY_VERIFY(frequency() > beforeMatchingSelection);
    QVERIFY(sameEntry());
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))
                && sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
    auto *matchingPanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(matchingPanel->property("historical").toBool());
    QCOMPARE(matchingPanel->property("detail").toString(), history.data(history.index(0),
             history.roleNames().key("placeDetail")).toString());
    waitForLayers(window);

    openSearch();
    selectHistory();
    // Each search action pushes a new SearchPage. The page used above may
    // already have been destroyed, so obtain dialogs from the current page.
    auto *activeSearchPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(activeSearchPage && activeSearchPage->isVisible());
    auto *historySettingsDialog = activeSearchPage->findChild<QObject *>(QStringLiteral("searchHistorySettingsDialog"));
    auto *clearHistoryDialog = activeSearchPage->findChild<QObject *>(QStringLiteral("clearSearchHistoryDialog"));
    QVERIFY(historySettingsDialog);
    QVERIFY(clearHistoryDialog);
    QVERIFY(history.record(QStringLiteral("A second place"), {}, {24.2, 56.9}));
    QCOMPARE(history.rowCount(), 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    // DelegateModel can retain a removed delegate with index -1 during transitions.
    // Find a live row, rather than the first matching object in the scene tree.
    std::function<QQuickItem *(QQuickItem *)> liveRemove = [&](QQuickItem *item) -> QQuickItem * {
        if (item->objectName() == QStringLiteral("searchHistoryEntry")
            && item->property("index").toInt() >= 0 && item->isVisible())
            return sceneItem(item, QStringLiteral("removeSearchHistoryEntry"));
        for (auto *child : item->childItems())
            if (auto *found = liveRemove(child))
                return found;
        return nullptr;
    };
    QTRY_VERIFY(liveRemove(window->contentItem()));
    auto *remove = liveRemove(window->contentItem());
    QVERIFY(remove->isVisible());
    QSignalSpy removeClicked(remove, SIGNAL(clicked()));
    QVERIFY(removeClicked.isValid());
    const QPoint removeCenter = sceneCenter(remove);
    QVERIFY(QRect(QPoint(0, 0), window->size()).contains(removeCenter));
    saveScreenshot(window, QStringLiteral("phone-search-history-before-remove.png"));
    QTest::touchEvent(window, touch).press(0, removeCenter, window);
    QTest::touchEvent(window, touch).release(0, removeCenter, window);
    QTest::qWait(300);
    QTRY_COMPARE(removeClicked.size(), 1);
    QTRY_COMPARE(history.rowCount(), 1);
    SearchHistory reloaded(directory.filePath(QStringLiteral("search-history.json")));
    QCOMPARE(reloaded.rowCount(), 1);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("searchHistoryEnabled") && item("searchHistoryEnabled")->isVisible());
    // The dialog assigns this button's name onOpened, after its entry transition.
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    tap(QStringLiteral("searchHistoryEnabled"));
    QTRY_VERIFY(!history.enabled());
    tap(QStringLiteral("closeSearchHistorySettings"));
    // The underlying page is already visible while the modal exit transition
    // still consumes touches. Wait until the overlay is actually gone.
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    QTRY_VERIFY(item("searchPlaceholder") && item("searchPlaceholder")->isVisible());
    QTRY_COMPARE(item("searchResults")->property("count").toInt(), 0);
    QCOMPARE(item("searchPlaceholder")->property("text").toString(), QStringLiteral("No history"));
    QVERIFY(history.record(QStringLiteral("Ignored"), {}, {0, 0}));
    QCOMPARE(history.count(), 1);
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("searchHistoryEnabled") && item("searchHistoryEnabled")->isVisible());
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    tap(QStringLiteral("searchHistoryEnabled"));
    QTRY_VERIFY(history.enabled());
    map->search()->selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(clearHistoryDialog->property("opened").toBool());
    QTRY_VERIFY(item("cancelClearSearchHistory") && item("cancelClearSearchHistory")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-clear-search-history.png"));
    tap(QStringLiteral("cancelClearSearchHistory"));
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QCOMPARE(history.count(), 1);
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(item("confirmClearSearchHistory") && item("confirmClearSearchHistory")->isVisible());
    tap(QStringLiteral("confirmClearSearchHistory"));
    QTRY_COMPARE(history.count(), 0);
    QVERIFY(map->search()->recentCategories().isEmpty());
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    QTRY_VERIFY(item("searchPlaceholder") && item("searchPlaceholder")->isVisible());
    map->search()->selectCategory(QStringLiteral("shop"));
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    QTRY_VERIFY(item("clearSearchHistory") && item("clearSearchHistory")->isEnabled());
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(item("confirmClearSearchHistory") && item("confirmClearSearchHistory")->isVisible());
    tap(QStringLiteral("confirmClearSearchHistory"));
    QTRY_VERIFY(map->search()->recentCategories().isEmpty());
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    tap(QStringLiteral("searchCategories"));
    map->search()->selectCategory(QStringLiteral("sustenance"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_VERIFY(item("searchMorePlaces") && item("searchMorePlaces")->isVisible());
    QCOMPARE(map->search()->searchRadius(), 10000);
    tap(QStringLiteral("searchMorePlaces"));
    QCOMPARE(map->search()->searchRadius(), 20000);
    QTRY_VERIFY(!map->search()->busy());
    map->search()->setQuery(QStringLiteral("cafe"));
    QCOMPARE(map->search()->searchRadius(), 10000);
    map->search()->setQuery(QStringLiteral("unlikely nonexistent place name 12345"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_VERIFY(item("searchMoreEmptyMessage") && item("searchMoreEmptyMessage")->isVisible());
    QVERIFY(item("searchMorePlaces")->isVisible());
    QVERIFY(!item("searchPlaceholder")->isVisible());

    auto *query = item("placeQuery");
    auto *searchMore = item("searchMorePlaces");
    QVERIFY(query && searchMore);
    const auto *accessibleMore = QAccessible::queryAccessibleInterface(searchMore);
    QVERIFY(accessibleMore);
    QCOMPARE(accessibleMore->text(QAccessible::Description),
             item("searchMoreEmptyMessage")->property("text").toString());
    query->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(searchMore->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(map->search()->searchRadius(), 20000);
}

void MapViewTest::browsesOfflineAddressesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    {
        auto collection = std::make_shared<OsmAnd::ObfsCollection>();
        collection->addFile(QFileInfo(file.toLocalFile()));
        MapSearch distant;
        distant.setCenter(QPointF(-70.46783, 41.5));
        distant.setCollection(collection);
        distant.browseAddresses(MapSearch::City);
        distant.setQuery(QStringLiteral("Westbrook"));
        QTRY_VERIFY(!distant.busy());
        QCOMPARE(distant.rowCount(), 0);
        QVERIFY(distant.canSearchMore());
        distant.searchMore();
        QTRY_VERIFY(!distant.busy());
        QVERIFY(distant.rowCount() > 0);
        QCOMPARE(distant.data(distant.index(0), distant.roleNames().key("placeTitle")).toString(),
                 QStringLiteral("Westbrook"));
        // The last expansion must still include the fixture from a high
        // latitude: a 32-bit tile-space diameter overflows well before it.
        distant.setCenter(QPointF(-70.46783, 80));
        distant.setQuery(QStringLiteral("Westbroo"));
        distant.setQuery(QStringLiteral("Westbrook"));
        QTRY_VERIFY(!distant.busy());
        while (distant.canSearchMore()) {
            distant.searchMore();
            QTRY_VERIFY(!distant.busy());
        }
        QCOMPARE(distant.searchRadius(), 2160000);
        QVERIFY(distant.rowCount() > 0);
        QCOMPARE(distant.data(distant.index(0), distant.roleNames().key("placeTitle")).toString(),
                 QStringLiteral("Westbrook"));
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(-70.46783, 43.75258), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchAddress")));
    waitForLayers(window);

    auto *search = map->search();
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    search->setSettings(settings);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto firstTitle = [search, titleRole] { return search->data(search->index(0), titleRole).toString(); };
    tap(QStringLiteral("searchAddress"));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    QVERIFY(search->rowCount() <= 15);
    saveScreenshot(window, QStringLiteral("phone-search-address.png"));

    auto *addressCoordinates = sceneItem(window->contentItem(), QStringLiteral("addressCoordinateSearch"));
    QTRY_VERIFY(addressCoordinates && addressCoordinates->isVisible());
    QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(
        addressCoordinates->mapRectToScene(addressCoordinates->boundingRect())));
    search->setQuery(QStringLiteral("Westbrook"));
    QTRY_VERIFY(!addressCoordinates->isVisible());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchByCity"))->isVisible());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchByPostcode"))->isVisible());
    search->setQuery(QString());
    QTRY_VERIFY(addressCoordinates->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("searchByCity"))->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("searchByPostcode"))->isVisible());
    tap(QStringLiteral("addressCoordinateSearch"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))
                && sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))
                || !sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))->isVisible());

    tap(QStringLiteral("searchByPostcode"));
    QTRY_COMPARE(search->addressMode(), MapSearch::Postcode);
    QVERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    auto *postcodeQuery = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(postcodeQuery && postcodeQuery->isVisible());
    const auto queryPosition = sceneCenter(postcodeQuery);
    QTest::touchEvent(window, touch).press(0, queryPosition, window);
    QTest::touchEvent(window, touch).release(0, queryPosition, window);
    QTRY_VERIFY(postcodeQuery->hasActiveFocus());
    for (const auto character : QStringLiteral("WESTBROOK"))
        QTest::keyClick(window, character.toLatin1());
    QTRY_VERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchMorePlaces"))
                && sceneItem(window->contentItem(), QStringLiteral("searchMorePlaces"))->isVisible());
    tap(QStringLiteral("searchMorePlaces"));
    QCOMPARE(search->searchRadius(), 20000);
    QTRY_VERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    saveScreenshot(window, QStringLiteral("phone-search-postcode-further.png"));
    tap(QStringLiteral("backAddressScope"));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    tap(QStringLiteral("searchByCity"));
    QTRY_COMPARE(search->addressMode(), MapSearch::City);
    search->setQuery(QStringLiteral("Westbrook"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(), QStringLiteral("Westbrook"));
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    const int lastIndex = results->property("count").toInt() - 1;
    QVERIFY(lastIndex >= 0);
    QVERIFY(results->setProperty("currentIndex", lastIndex));
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, lastIndex), Q_ARG(int, 2)));
    QTRY_VERIFY(results->property("currentItem").value<QQuickItem *>());
    results->property("currentItem").value<QQuickItem *>()->forceActiveFocus();
    auto *searchMore = sceneItem(window->contentItem(), QStringLiteral("searchMorePlaces"));
    QVERIFY(searchMore && searchMore->isVisible());
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(searchMore->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(results->property("currentItem").value<QQuickItem *>()->hasActiveFocus());
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, 0), Q_ARG(int, 2)));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    tap(QStringLiteral("searchResult"));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Westbrook"));
    QCOMPARE(search->lastCityName(), QStringLiteral("Westbrook"));
    MapSearch reopened;
    reopened.setSettings(settings);
    QCOMPARE(reopened.lastCityName(), QStringLiteral("Westbrook"));

    tap(QStringLiteral("searchAddress"));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    tap(QStringLiteral("searchLastCity"));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Westbrook"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    search->setQuery(QStringLiteral("Bridge Street"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(), QStringLiteral("Bridge Street"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    tap(QStringLiteral("searchResult"));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Bridge Street"));
    search->setQuery(QStringLiteral("100"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(), QStringLiteral("100"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    saveScreenshot(window, QStringLiteral("phone-search-house.png"));
    tap(QStringLiteral("searchResult"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
}

void MapViewTest::recordsTypedRouteAddressWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    SearchHistory searchHistory(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&searchHistory)},
                                 {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(-70.46783, 43.75258), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    auto *planner = map->routePlanner();
    NavigationHistoryRecorder recorder(planner, &navigation, [](const QPointF &, auto done) { done({}); });
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({{-70.49, 43.74}, {-70.45, 43.76}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(navigation.clear());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [window, touch, &item](const QString &name) {
        QQuickItem *control = nullptr;
        QTRY_VERIFY((control = item(name)) && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("routeStops"));
    waitForLayers(window);
    tap(QStringLiteral("replaceRouteDestination"));
    waitForLayers(window);
    tap(QStringLiteral("routePointSearch"));
    waitForLayers(window);
    tap(QStringLiteral("placeQuery"));
    auto *query = item(QStringLiteral("placeQuery"));
    QTRY_VERIFY(query && query->hasActiveFocus());
    for (const auto character : QStringLiteral("100 BRIDGE STREET WESTBROOK"))
        QTest::keyClick(window, character.toLatin1());
    auto *search = map->search();
    QTRY_VERIFY(!search->busy());
    QTRY_VERIFY(item(QStringLiteral("searchResult"))
                && item(QStringLiteral("searchResult"))->property("placeTitle").toString() == QStringLiteral("100"));
    const auto location = item(QStringLiteral("searchResult"))->property("placeLocation").toPointF();
    QCOMPARE(search->data(search->index(0), search->roleNames().key("navigationAddress")).toString(),
             QStringLiteral("Bridge Street 100, Westbrook"));
    tap(QStringLiteral("searchResult"));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    waitForLayers(window);
    QCOMPARE(searchHistory.count(), 0);
    QCOMPARE(navigation.count(), 0);
    tap(QStringLiteral("applyRouteStops"));
    QTRY_COMPARE(navigation.count(), 1);
    const auto address = navigation.backupEntries().first().toObject();
    QCOMPARE(address.value("pointDescription").toString(), QStringLiteral("address#Bridge Street 100, Westbrook"));
    QCOMPARE(address.value("longitude").toDouble(), location.x());
    QCOMPARE(address.value("latitude").toDouble(), location.y());
    const auto firstIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    const auto otherIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Other Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    QCOMPARE(firstIdentity, QStringLiteral("Bridge Street 100, Westbrook"));
    QCOMPARE(otherIdentity, QStringLiteral("Other Street 100, Westbrook"));
    QVERIFY(MapSearch::structuredHouseIdentity({}, QStringLiteral("100"), QStringLiteral("Westbrook")).isEmpty());
    QVERIFY(MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), {}, QStringLiteral("Westbrook")).isEmpty());
    QVERIFY(MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), QStringLiteral("100"), {}).isEmpty());
    planner->beginTo({location.x() + 0.001, location.y()}, {}, firstIdentity, true);
    QCOMPARE(navigation.count(), 1);
    const auto again = navigation.backupEntries().first().toObject();
    QCOMPARE(again.value("longitude").toDouble(), location.x());
    QCOMPARE(again.value("latitude").toDouble(), location.y());
    QVERIFY(again.value("intervalValues").toString() != address.value("intervalValues").toString());
    planner->beginTo({location.x() + 0.003, location.y()}, {}, otherIdentity, true);
    QVERIFY(navigation.record(QStringLiteral("Bridge Street 100, Westbrook"), {}, location));
    QVERIFY(navigation.recordPoi(QStringLiteral("Bridge Street 100, Westbrook"), {}, location, {}));
    QCOMPARE(navigation.count(), 4);
    SearchHistory reloaded(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reloaded.count(), 4);
    QVERIFY(reloaded.recordNavigationAddress(QStringLiteral("Bridge Street 100, Westbrook"), {location.x() + 0.002, location.y()}));
    QCOMPARE(reloaded.count(), 4);
    for (const auto &value : reloaded.backupEntries()) {
        const auto entry = value.toObject();
        if (entry.value("pointDescription").toString() == QStringLiteral("address#Bridge Street 100, Westbrook"))
            QCOMPARE(entry.value("longitude").toDouble(), location.x());
    }
    SearchHistory imported(directory.filePath("imported-navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(imported.importBackup(reloaded.backupEntries()));
    SearchHistory importedRestart(directory.filePath("imported-navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(importedRestart.count(), 4);
    int restoredAddresses = 0;
    for (const auto &value : importedRestart.backupEntries()) {
        const auto entry = value.toObject();
        if (entry.value("pointDescription").toString() == QStringLiteral("address#Bridge Street 100, Westbrook")) {
            ++restoredAddresses;
            QCOMPARE(entry.value("longitude").toDouble(), location.x());
            QCOMPARE(entry.value("latitude").toDouble(), location.y());
        }
    }
    QCOMPARE(restoredAddresses, 1);
}

void MapViewTest::searchesFullOfflineAddressWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(-70.46783, 43.75258), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    const auto queryCenter = sceneCenter(query);
    QTest::touchEvent(window, touch).press(0, queryCenter, window);
    QTest::touchEvent(window, touch).release(0, queryCenter, window);
    QTRY_VERIFY(query->hasActiveFocus());
    for (const auto character : QStringLiteral("100 BRIDGE STREET WESTBROOK"))
        QTest::keyClick(window, character.toLatin1());
    auto *search = map->search();
    QCOMPARE(search->query().toLower(), QStringLiteral("100 bridge street westbrook"));
    QTRY_VERIFY(!search->busy());
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto detailRole = search->roleNames().key("placeDetail");
    const auto first = [&] { return search->data(search->index(0), titleRole).toString(); };
    QCOMPARE(first(), QStringLiteral("100"));
    QCOMPARE(search->data(search->index(0), detailRole).toString(), QStringLiteral("Bridge Street, Westbrook"));

    search->setQuery(QStringLiteral("Westbrook, Bridge Street 100"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(first(), QStringLiteral("100"));
    QCOMPARE(search->data(search->index(0), detailRole).toString(), QStringLiteral("Bridge Street, Westbrook"));

    search->setQuery(QStringLiteral("999999 Bridge Street Westbrook"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(first(), QStringLiteral("Bridge Street"));
    QCOMPARE(search->data(search->index(0), detailRole).toString(), QStringLiteral("Westbrook"));

    search->setQuery(QStringLiteral("100 Bridge Street Westbrook"));
    QTRY_VERIFY(!search->busy());
    const auto firstRow = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchResult")); };
    QTRY_VERIFY(firstRow() && firstRow()->isVisible());
    QTRY_COMPARE(firstRow()->property("placeTitle").toString(), QStringLiteral("100"));
    saveScreenshot(window, QStringLiteral("phone-search-full-address.png"));
    const auto position = sceneCenter(firstRow());
    const auto location = firstRow()->property("placeLocation").toPointF();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
    auto *addressPanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QCOMPARE(addressPanel->property("placeAddress").toString(), QStringLiteral("100 Bridge Street, Westbrook"));
    QVERIFY(addressPanel->property("shareMessage").toString().contains(QStringLiteral("100 Bridge Street, Westbrook")));
    waitForLayers(window);
    const auto tapControl = [window, touch](const QString &name) {
        auto *control = sceneItem(window->contentItem(), name);
        QVERIFY(control && control->isVisible());
        revealControl(control);
        QVERIFY(!window->grabWindow().isNull());
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    tapControl(QStringLiteral("sharePlace"));
    auto *shareDialog = window->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QVERIFY(shareDialog);
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    tapControl(QStringLiteral("copyPlaceAddress"));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("100 Bridge Street, Westbrook"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    tapControl(QStringLiteral("sharePlace"));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    tapControl(QStringLiteral("copyPlaceShareCoordinates"));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("%1, %2")
        .arg(location.y(), 0, 'f', 6).arg(location.x(), 0, 'f', 6));
}

void MapViewTest::searchesOfflinePostcodes()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("saintLys"), directory);
    QVERIFY(file.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    QVERIFY(collection->addFile(file.toLocalFile()) >= 0);
    MapSearch search;
    search.setCenter(QPointF(1.1775204, 43.51404));
    search.setCollection(collection);
    search.browseAddresses(MapSearch::Postcode);
    search.setQuery(QStringLiteral("31470"));
    QTRY_VERIFY(!search.busy());
    const auto title = search.roleNames().key("placeTitle");
    const auto detail = search.roleNames().key("placeDetail");
    QCOMPARE(search.data(search.index(0), title).toString(), QStringLiteral("31470"));
    QCOMPARE(search.data(search.index(0), detail).toString(), QStringLiteral("Postcode"));
    QVERIFY(search.enterAddress(0));
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.addressScope(), QStringLiteral("31470"));
    QVERIFY(search.rowCount() > 0);
}

void MapViewTest::selectsMapPoiWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showMaximized();
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, QPointF(13.73815, 51.04933), 17);
    QTRY_COMPARE(map->openedMaps(), maps);
    map->search()->setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!map->search()->busy());
    const auto locationRole = map->search()->roleNames().key("placeLocation");
    const auto suggestionRole = map->search()->roleNames().key("categorySuggestion");
    const auto placeRow = [&] {
        for (int row = 0; row < map->search()->rowCount(); ++row) {
            const auto index = map->search()->index(row);
            if (!map->search()->data(index, suggestionRole).toBool()
                && !map->search()->data(index, locationRole).toPointF().isNull())
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(placeRow() >= 0);
    const auto location = map->search()->data(map->search()->index(placeRow()), locationRole).toPointF();
    map->showPlace(location);
    map->clearSelectedPlace();
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);

    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    MapSession session(*map, settings);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    waitForLayers(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("poiCategoriesDialog"));
    QVERIFY(dialog);
    auto *categoryList = qobject_cast<QQuickItem *>(dialog->property("contentItem").value<QObject *>());
    QVERIFY(categoryList);
    QVERIFY(categoryList->property("model").toList().isEmpty());
    auto *category = sceneItem(window->contentItem(), QStringLiteral("poiCategory-sustenance"));
    QVERIFY(category && category->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(sceneCenter(category));
    QTRY_COMPARE(map->poiCategories(), QStringList{QStringLiteral("sustenance")});
    QCOMPARE(settings.value(QStringLiteral("map/poiCategories")).toStringList(), map->poiCategories());
    auto *configList = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(configList);
    const auto entries = configList->property("model").toList();
    int categoryIndex = 0;
    while (categoryIndex < entries.size()
           && !entries.at(categoryIndex).toMap().value(QStringLiteral("poiCategories")).toBool())
        ++categoryIndex;
    QVERIFY(categoryIndex < entries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex",
        Q_ARG(int, categoryIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *more = sceneItem(window->contentItem(), QStringLiteral("openPoiCategories"));
    QTRY_VERIFY(more && more->isVisible());
    tap(sceneCenter(more));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    const auto available = categoryList->property("model").toList();
    QVERIFY(!available.isEmpty());
    const auto key = available.first().toMap().value(QStringLiteral("key")).toString();
    QVERIFY(!key.isEmpty());
    const auto choiceName = QStringLiteral("poiCategoryChoice-") + key;
    auto *choice = sceneItem(window->contentItem(), choiceName);
    QTRY_VERIFY(choice && choice->isVisible());
    const bool wasSelected = map->poiCategories().contains(key);
    tap(sceneCenter(choice));
    QTRY_COMPARE(map->poiCategories().contains(key), !wasSelected);
    QCOMPARE(settings.value(QStringLiteral("map/poiCategories")).toStringList(), map->poiCategories());
    tap(sceneCenter(choice));
    QTRY_COMPARE(map->poiCategories().contains(key), wasSelected);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(categoryList->property("model").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(!categoryList->property("model").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    map->setPoiCategories({});
    const auto filterId = map->search()->saveCustomFilter({}, QStringLiteral("Beer garden overlay"), {},
        {{QStringLiteral("sustenance"), QStringList{QStringLiteral("biergarten")}}});
    QVERIFY(!filterId.isEmpty());
    int filterIndex = 0;
    while (filterIndex < entries.size()
           && !entries.at(filterIndex).toMap().value(QStringLiteral("poiFilters")).toBool())
        ++filterIndex;
    QVERIFY(filterIndex < entries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex",
        Q_ARG(int, filterIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *filtersButton = sceneItem(window->contentItem(), QStringLiteral("openPoiFilters"));
    QTRY_VERIFY(filtersButton && filtersButton->isVisible());
    tap(sceneCenter(filtersButton));
    auto *filtersDialog = window->findChild<QObject *>(QStringLiteral("poiFiltersDialog"));
    QTRY_VERIFY(filtersDialog && filtersDialog->property("opened").toBool());
    auto *filtersList = sceneItem(window->contentItem(), QStringLiteral("poiFiltersList"));
    QVERIFY(filtersList);
    const auto filters = filtersList->property("model").toList();
    int selectedIndex = 0;
    while (selectedIndex < filters.size()
           && filters.at(selectedIndex).toMap().value(QStringLiteral("key")).toString() != filterId)
        ++selectedIndex;
    QVERIFY(selectedIndex < filters.size());
    QVERIFY(QMetaObject::invokeMethod(filtersList, "positionViewAtIndex",
        Q_ARG(int, selectedIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *filterChoice = sceneItem(window->contentItem(), QStringLiteral("poiFilter-") + filterId);
    QTRY_VERIFY(filterChoice && filterChoice->isVisible());
    tap(sceneCenter(filterChoice));
    QTRY_COMPARE(map->poiFilters(), QStringList{filterId});
    QCOMPARE(settings.value(QStringLiteral("map/appearance/default/poiFilters")).toStringList(), map->poiFilters());
    QVERIFY(QMetaObject::invokeMethod(filtersDialog, "close"));
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QSignalSpy poiSelected(map, &MapView::poiSelected);
    tap(sceneCenter(map));
    QTRY_VERIFY_WITH_TIMEOUT(!poiSelected.isEmpty(), 5000);
    QTRY_VERIFY(panel->isVisible());
    const auto name = sceneItem(panel, QStringLiteral("placeName"))->property("text").toString();
    const auto description = name + QStringLiteral(" / ") + panel->property("detail").toString();
    QVERIFY2(name.contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive), qPrintable(description));
    QVERIFY(QLineF(panel->property("location").toPointF(), location).length() < 0.00005);
    saveScreenshot(window, QStringLiteral("phone-map-poi.png"));
    OsmAnd::Amenity contact(nullptr);
    const auto phone = QStringLiteral("+1 234");
    contact.decodedValuesOverride.insert(QStringLiteral("phone"), phone);
    const auto poiDescription = QStringLiteral("Historic <bridge> & riverside");
    contact.decodedValuesOverride.insert(QStringLiteral("description"), poiDescription);
    contact.decodedValuesOverride.insert(QStringLiteral("description:en"), QStringLiteral("English fallback"));
    contact.decodedValuesOverride.insert(QStringLiteral("description:fr"), QStringLiteral("Description française"));
    const auto originalLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::French));
    const auto frenchDescription = OsmPoiEdits::details(contact).value(QStringLiteral("description")).toString();
    QLocale::setDefault(QLocale(QLocale::German));
    const auto defaultDescription = OsmPoiEdits::details(contact).value(QStringLiteral("description")).toString();
    contact.decodedValuesOverride.remove(QStringLiteral("description"));
    const auto fallbackDescription = OsmPoiEdits::details(contact).value(QStringLiteral("description")).toString();
    QLocale::setDefault(originalLocale);
    QCOMPARE(frenchDescription, QStringLiteral("Description française"));
    QCOMPARE(defaultDescription, poiDescription);
    QCOMPARE(fallbackDescription, QStringLiteral("English fallback"));
    contact.decodedValuesOverride.insert(QStringLiteral("description"), poiDescription);
    contact.decodedValuesOverride.remove(QStringLiteral("description:en"));
    contact.decodedValuesOverride.remove(QStringLiteral("description:fr"));
    QVERIFY(panel->setProperty("osmPoi", OsmPoiEdits::details(contact)));
    auto *descriptionLabel = sceneItem(panel, QStringLiteral("poiDescription"));
    QTRY_VERIFY(descriptionLabel && descriptionLabel->isVisible());
    QCOMPARE(descriptionLabel->property("text").toString(), poiDescription);
    auto *copyDescription = sceneItem(panel, QStringLiteral("copyPoiDescription"));
    QVERIFY(copyDescription);
    revealControl(copyDescription);
    QGuiApplication::clipboard()->clear();
    copyDescription->forceActiveFocus();
    QTRY_VERIFY(copyDescription->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), poiDescription);
    const auto phoneButton = [panel] { return sceneItem(panel, QStringLiteral("poiContact-phone")); };
    QTRY_VERIFY(phoneButton() && phoneButton()->isVisible());
    revealControl(phoneButton());
    QVERIFY(!window->grabWindow().isNull());
    const auto position = sceneCenter(phoneButton());
    QGuiApplication::clipboard()->clear();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), phone);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *copyContact = sceneItem(panel, QStringLiteral("copyPoiContact-phone"));
    QTRY_VERIFY(copyContact && copyContact->isVisible());
    revealControl(copyContact);
    QGuiApplication::clipboard()->clear();
    copyContact->forceActiveFocus();
    QTRY_VERIFY(copyContact->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), phone);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    waitForLayers(window);
    close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTest::qWait(1500);
    const auto withoutLabels = mapImage(window);
    saveScreenshot(window, QStringLiteral("phone-map-poi-no-labels.png"));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    waitForLayers(window);
    configList = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(configList);
    const auto newEntries = configList->property("model").toList();
    int labelIndex = 0;
    while (labelIndex < newEntries.size() && !newEntries.at(labelIndex).toMap().value(QStringLiteral("poiLabels")).toBool())
        ++labelIndex;
    QVERIFY(labelIndex < newEntries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtBeginning"));
    QTRY_VERIFY(configList->property("atYBeginning").toBool());
    QTRY_VERIFY(!configList->property("moving").toBool());
    QVERIFY(configList->property("contentHeight").toReal() > configList->height());
    for (int attempt = 0; attempt < 12 && !configList->property("atYEnd").toBool(); ++attempt) {
        const auto before = configList->property("contentY").toReal();
        const auto start = configList->mapToScene(QPointF(configList->width() / 2, configList->height() * 0.82)).toPoint();
        const auto end = configList->mapToScene(QPointF(configList->width() / 2, configList->height() * 0.22)).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!configList->property("moving").toBool()
                    && configList->property("contentY").toReal() > before);
    }
    QVERIFY(configList->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-scrolled-bottom.png"));
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex", Q_ARG(int, labelIndex), Q_ARG(int, 2)));
    QQuickItem *labels = nullptr;
    QTRY_VERIFY((labels = sceneItem(window->contentItem(), QStringLiteral("showPoiLabels")))
                && labels->isVisible() && configList->contains(configList->mapFromScene(sceneCenter(labels))));
    QTRY_VERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-switch-unchecked.png"));
    auto *indicator = qvariant_cast<QQuickItem *>(labels->property("indicator"));
    QTRY_VERIFY(indicator && indicator->isVisible());
    for (const bool expected : {true, false, true}) {
        const auto position = sceneCenter(indicator);
        QVERIFY(labels->contains(labels->mapFromScene(position)));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(labels->property("pressed").toBool());
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_COMPARE(map->showPoiLabels(), expected);
        QTRY_COMPARE(labels->property("checked").toBool(), expected);
        QCOMPARE(settings.value(QStringLiteral("map/appearance/default/showPoiLabels")).toBool(), expected);
        if (expected)
            saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-switch-checked.png"));
    }
    close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTest::qWait(1500);
    const auto withLabels = mapImage(window);
    QVERIFY(!withoutLabels.isNull());
    QVERIFY(!withLabels.isNull());
    QVERIFY(withLabels != withoutLabels);
    saveScreenshot(window, QStringLiteral("phone-map-poi-labels.png"));
}
