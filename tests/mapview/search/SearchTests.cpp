#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchLinkTest.h"
#include "SearchMapWindow.h"
#include "SearchTestSupport.h"
#include "desktop/GeoLink.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "places/Favorites.h"
#include "search/CoordinateFormats.h"
#include "search/MapSearch.h"
#include "search/SearchHistory.h"
#include "settings/UnitFormatter.h"
#include "tracks/Tracks.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineF>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>

#include <memory>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

void StartupSearchScenariosTest::searchesPlusCodeLocalitiesInObf()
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
}

void SearchLinkTest::discardsClosedOuterSearchOrigin()
{
    const QPointF origin(37.62940, 55.75138);
    const QPointF locationOrigin(77.18, 28.57);
    const QPointF movedCenter(-9.39, 38.80);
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

void StartupSearchScenariosTest::selectsInitialSearchOriginWithDeviceFix()
{
    auto *source = new TestPositionSource;
    MapLocation locationSource(source);
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("location"), QVariant::fromValue(&locationSource)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.159547, 56.92607)).length() < 0.00001);
    QVERIFY(!locationSource.following());
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action);
    const auto center = map->center();
    const QGeoCoordinate geoCenter(center.y(), center.x());
    struct OriginCase { int meters; int seconds; bool expectMapCenter; };
    for (const auto [meters, seconds, expectMapCenter] : {OriginCase{40, 1, false}, OriginCase{60, 2, true}}) {
        const auto coordinate = geoCenter.atDistanceAndAzimuth(meters, 0);
        const auto distance = geoCenter.distanceTo(coordinate);
        QVERIFY(expectMapCenter ? distance > 50 : distance < 50);
        const QPointF fix(coordinate.longitude(), coordinate.latitude());
        source->report(fix, seconds, 10, 0);
        QTRY_COMPARE(locationSource.deviceCoordinate(), QGeoCoordinate(fix.y(), fix.x(), 35));
        QVERIFY(!locationSource.following());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        auto *page = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
        QVERIFY(page && page->isVisible());
        QTRY_VERIFY(!map->search()->busy());
        QCOMPARE(map->search()->resultUsesMapCenter(), expectMapCenter);
        QCOMPARE(map->search()->resultOrigin(), expectMapCenter ? center : fix);
        QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
    }
}

void StartupSearchScenariosTest::searchesOfflineMapsOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("a13"), directory);
    QVERIFY(file.isLocalFile());
    auto *source = new TestPositionSource;
    MapLocation locationSource(source);
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap(), file}},
                        {QStringLiteral("location"), QVariant::fromValue(&locationSource)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    QVERIFY(window->property("profiles").isNull());
    const QList<QUrl> maps{testMap(), file};
    QTRY_COMPARE(map->openedMaps(), maps);
    map->restoreMaps(maps, QPointF(77.18, 28.57), 14);
    QTRY_VERIFY(QLineF(map->center(), QPointF(77.18, 28.57)).length() < 0.00001);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, query));
    QTRY_VERIFY((query = sceneItem(window->contentItem(), QStringLiteral("placeQuery")))
                && query->hasActiveFocus());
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
    QTRY_VERIFY(distance() && distance()->isVisible());
    const auto centerDistance = distance()->property("text").toString();
    QVERIFY(!centerDistance.isEmpty());
    QVERIFY(!item("searchAround")->isVisible());
    source->report({77.18, 29.27}, 1, 10, 0);
    QTRY_VERIFY(item("searchAround")->isVisible());
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    source->report({77.18, 29.29}, 2, 10, 0);
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchAround")));
    QTRY_VERIFY(item("searchAroundMyLocation") && item("searchAroundMyLocation")->isVisible());
    auto *originMenu = item("searchAround")->findChild<QObject *>(QStringLiteral("searchAroundMenu"));
    QVERIFY(originMenu);
    QTRY_VERIFY(originMenu->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-search-around.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchAroundMyLocation")));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchAround")));
    QTRY_VERIFY(item("searchAroundMapCenter") && item("searchAroundMapCenter")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchAroundMapCenter")));
    QTRY_VERIFY(!map->search()->busy() && map->search()->resultUsesMapCenter());
    QTRY_VERIFY(row() && row()->isVisible() && distance() && distance()->isVisible());
    QCOMPARE(row()->property("placeTitle").toString(), QStringLiteral("A-13"));
    QCOMPARE(distance()->property("text").toString(), centerDistance);
    saveScreenshot(window, QStringLiteral("phone-search.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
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
    saveScreenshot(window, QStringLiteral("phone-search-place.png"));
}

void StartupSearchScenariosTest::searchesNearbyPlaceWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("Nearby.gpx")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test</name><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
    file.close();
    Tracks tracks(directory.path());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF favoriteLocation(24.15, 56.93);
    for (int index = 0; index < 5; ++index)
        QVERIFY(favorites.add(QStringLiteral("Camp %1").arg(index), QStringLiteral("Outdoors"), favoriteLocation));
    const QJsonObject track{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Nearby.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{track}));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                        {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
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
    auto *search = map->search();
    search->setQuery(QStringLiteral("Outdoors"));
    QTRY_VERIFY(!search->busy());
    int favoriteGroupRow = -1;
    for (int row = 0; row < search->rowCount(); ++row) {
        if (search->canEnterFavoriteGroup(row)) {
            favoriteGroupRow = row;
            break;
        }
    }
    QVERIFY(favoriteGroupRow >= 0);
    QVERIFY(search->enterFavoriteGroup(favoriteGroupRow));
    QTRY_COMPARE(search->favoriteScope(), QStringLiteral("Outdoors"));
    tapPlaceAction(window, touch, "searchNearbyPlace");
    waitForLayers(window);
    QTRY_VERIFY(search->favoriteScope().isEmpty());
    QVERIFY(search->query().isEmpty());
    QVERIFY(!panel->isVisible());
    QPointer<QQuickItem> nearbySearchPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(nearbySearchPage && nearbySearchPage->isVisible());
    auto *pageStack = window->property("pageStack").value<QObject *>();
    QVERIFY(pageStack);
    auto *layers = pageStack->property("layers").value<QObject *>();
    QVERIFY(layers);
    const int nearbyDepth = layers->property("depth").toInt();
    QVERIFY(nearbyDepth > 1);
    QVERIFY(QMetaObject::invokeMethod(nearbySearchPage, "closeRequested"));
    waitForLayers(window);
    QTRY_COMPARE(layers->property("depth").toInt(), nearbyDepth - 1);
    QTRY_VERIFY(!nearbySearchPage || !nearbySearchPage->isVisible());
    QVERIFY(!panel->isVisible());
    QVERIFY(layersReady(window));

    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    map->search()->setQuery(QStringLiteral("stale nearby query"));
    map->search()->selectCategory("sustenance");
    QTRY_VERIFY(!map->search()->busy());
    QCOMPARE(map->search()->query(), QStringLiteral("stale nearby query"));
    QCOMPARE(map->search()->category(), QStringLiteral("sustenance"));
    map->search()->beginOriginSession(outer.get(), outerOrigin, true);
    QTRY_VERIFY(!map->search()->busy()
                && map->search()->resultOrigin() == outerOrigin
                && map->search()->resultUsesMapCenter());
    QVERIFY(selected != map->center());
    tapPlaceAction(window, touch, "searchNearbyPlace");
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-place-nearby-search.png"));
    QPointer<QQuickItem> searchPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(searchPage && searchPage->isVisible());
    QTRY_VERIFY(!map->search()->busy()
                && map->search()->resultOrigin() == selected
                && map->search()->resultUsesMapCenter());
    QVERIFY(selected != map->center());
    QVERIFY(map->search()->query().isEmpty());
    QVERIFY(map->search()->category().isEmpty());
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
    QVERIFY(searchPage && searchPage->isVisible());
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

static void populateFavoriteGroups(Favorites &favorites, const QPointF &location)
{
    QVERIFY(favorites.addFavorite(QStringLiteral("River walk"), QStringLiteral("Travel"), location,
                                  QStringLiteral("Riverside"), QStringLiteral("12 River Road"), {}));
    QVERIFY(favorites.add(QStringLiteral("Hidden river"), QStringLiteral("Hidden"), location));
    QVERIFY(favorites.editGroup(QStringLiteral("Hidden"), QStringLiteral("Hidden"),
                               QStringLiteral("#123abc"), false, false));
    for (int index = 0; index < 5; ++index)
        QVERIFY(favorites.add(QStringLiteral("Camp %1").arg(index), QStringLiteral("Outdoors"), location));
}

template<typename Find, typename Tap, typename Row>
static void shareRiverAddress(QQuickWindow *window, QPointingDevice *touch,
                              const Find &item, const Tap &tap, const Row &riverRow)
{
    auto *results = item("searchResults");
    QVERIFY(results);
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, riverRow()), Q_ARG(int, 2)));
    QQuickItem *riverItem = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, riverItem),
                                          Q_ARG(int, riverRow())) && riverItem && riverItem->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, riverItem));
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QVERIFY(item("placeName"));
    QCOMPARE(item("placeName")->property("text").toString(), QStringLiteral("River walk"));
    QVERIFY(item("placePanel")->property("saved").toBool());
    QCOMPARE(item("placePanel")->property("placeAddress").toString(), QStringLiteral("12 River Road"));
    QVERIFY(item("favoritePlace") && !item("favoritePlace")->isEnabled());
    QVERIFY(layersReady(window));
    QVERIFY(item("sharePlace"));
    revealControl(item("sharePlace"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("sharePlace"));
    auto *shareDialog = window->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QTRY_VERIFY(shareDialog && shareDialog->property("opened").toBool());
    const auto beforeCopy = QStringLiteral("before favorite address copy");
    QGuiApplication::clipboard()->setText(beforeCopy);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), beforeCopy);
    QVERIFY(tap("copyPlaceAddress"));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("12 River Road"));
    QTRY_VERIFY(!shareDialog->property("visible").toBool());
}

template<typename Find, typename Tap, typename Type, typename Title, typename Row>
static void browseFavoriteGroups(QQuickWindow *window, MapSearch *search, const Find &item,
                                 const Tap &tap, const Type &type, const Title &title, const Row &riverRow)
{
    QVERIFY(type(QStringLiteral("river")));
    QTRY_VERIFY(riverRow() >= 0);
    QVERIFY(type(QStringLiteral("travel")));
    QTRY_COMPARE(search->query(), QStringLiteral("travel"));
    QTRY_VERIFY(riverRow() >= 0);
    QVERIFY(type(QStringLiteral("outdoors")));
    QTRY_COMPARE(title(), QStringLiteral("Outdoors"));
    QTRY_VERIFY(item("searchResult") && item("searchResult")->property("canEnterGroup").toBool());
    QVERIFY(tap("searchResult"));
    QTRY_COMPARE(search->favoriteScope(), QStringLiteral("Outdoors"));
    QTRY_COMPARE(search->rowCount(), 5);
    saveScreenshot(window, QStringLiteral("phone-favorite-search.png"));
    QVERIFY(tap("backFavoriteScope"));
    QTRY_VERIFY(search->favoriteScope().isEmpty());
    QCOMPARE(search->query(), QStringLiteral("outdoors"));
    QVERIFY(type(QStringLiteral("travel")));
    QTRY_VERIFY(riverRow() >= 0);
}

void StartupSearchScenariosTest::searchesFavoritesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF location(24.15, 56.93);
    populateFavoriteGroups(favorites, location);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    QVERIFY(window);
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
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, item](const char *name) {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    const auto type = [window, item, tap](const QString &text) {
        if (!tap("placeQuery") || !QTest::qWaitFor([&] {
                auto *query = item("placeQuery");
                return query && query->hasActiveFocus();
            }))
            return false;
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const auto letter : text)
            QTest::keyClick(window, letter.toLatin1());
        return true;
    };
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto title = [search, titleRole] { return search->data(search->index(0), titleRole).toString(); };
    const auto riverRow = [&] {
        for (int row = 0; row < search->rowCount(); ++row)
            if (search->data(search->index(row), titleRole).toString() == u"River walk")
                return row;
        return -1;
    };

    browseFavoriteGroups(window, search, item, tap, type, title, riverRow);
    if (QTest::currentTestFailed())
        return;
    shareRiverAddress(window, touch, item, tap, riverRow);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    search->setQuery(QStringLiteral("river"));
    QTRY_VERIFY(riverRow() >= 0);
    QVERIFY(favorites.remove(0));
    QTRY_VERIFY(riverRow() < 0);
}
