#include "MapViewTest.h"
#include "SearchMapWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/CoordinateFormats.h"
#include "search/MapSearch.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QLineF>
#include <QMetaObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <utility>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

void MapViewTest::opensCoordinateResultWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    SearchMapWindow fixture;
    fixture.openWithStartupMap(profiles);
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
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
    if (QTest::currentTestFailed())
        return;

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
    if (QTest::currentTestFailed())
        return;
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
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-osm-search-link-result.png"));
    panel->setHeight(panel->parentItem()->height() - 10);
    QTRY_VERIFY(zoomPanel->isVisible());
    QTRY_VERIFY(zoomPanel->mapToScene(QPointF()).y() >= 0);

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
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
    if (QTest::currentTestFailed())
        return;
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
    if (QTest::currentTestFailed())
        return;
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
    QTRY_VERIFY(item("placeQuery"));
    map->search()->setQuery({});
    QTRY_VERIFY(item("searchEverywhere") && item("searchEverywhere")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchEverywhere")));
    QTRY_VERIFY(item("advancedCoordinateSearch") && item("advancedCoordinateSearch")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("advancedCoordinateSearch")));
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("geo:56.98,24.1?z=13")));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showCoordinateSearch")));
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
    SearchMapWindow fixture;
    fixture.openWithStartupMap(profiles);
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto *const completionName = "completeCoordinateSearch";
    const auto offersCompletion = [&] { return item(completionName) && item(completionName)->isVisible(); };

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item("advancedCoordinateSearch")));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, "));
    QCOMPARE(item("coordinateSearchFirst")->property("cursorPosition").toInt(), 7);
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    // The ordinary Coordinates action also carries a partial latitude forward.
    map->search()->setQuery(QStringLiteral("  -12.5,  "));
    QTRY_VERIFY(offersCompletion());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("advancedCoordinateSearch")));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->isVisible());
    QCOMPARE(ordinaryDialog->property("formatId").toString(), QStringLiteral("builtin:ddd"));
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("12.5, "));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showCoordinateSearch")));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
    QTRY_VERIFY(ordinaryDialog->property("opened").toBool());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("12.5, "));
    QCOMPARE(ordinaryDialog->property("message").toString(), QString());
    QVERIFY(QMetaObject::invokeMethod(ordinaryDialog, "close"));
    QTRY_VERIFY(!ordinaryDialog->property("opened").toBool());

    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(offersCompletion());
    map->search()->setQuery(QString());
    QTRY_VERIFY(item("searchAddress") && item("searchAddress")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchAddress")));
    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(!offersCompletion());
    map->search()->setQuery(QString());
    QTRY_VERIFY(item("searchEverywhere") && item("searchEverywhere")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("searchEverywhere")));
    auto *query = item("placeQuery");
    QVERIFY(query);
    QVERIFY(CheckedTouch::tapControl(window, touch, query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const auto key : {Qt::Key_S, Qt::Key_Space, Qt::Key_1, Qt::Key_2, Qt::Key_Period, Qt::Key_5})
        QTest::keyClick(window, key);
    QTRY_VERIFY(offersCompletion());
    QVERIFY(item(completionName)->property("text").toString().contains(QStringLiteral("-12.5")));
    saveScreenshot(window, QStringLiteral("phone-partial-coordinate-offer.png"));

    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showCoordinateSearch")));
    QTRY_VERIFY(item("coordinateSearchError") && item("coordinateSearchError")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, input));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item(completionName)));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("56.95, "));
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showCoordinateSearch")));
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
    SearchMapWindow fixture;
    fixture.openWithStartupMap(profiles);
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    map->search()->setQuery(QStringLiteral("S 12.5"));
    QTRY_VERIFY(item("completeCoordinateSearch") && item("completeCoordinateSearch")->isVisible());
    QCOMPARE(item("completeCoordinateSearch")->property("text").toString(),
             QStringLiteral("Complete coordinates: -12.5"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("completeCoordinateSearch")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("coordinateSearchFirst") && item("coordinateSearchFirst")->hasActiveFocus());
    QCOMPARE(dialog->property("formatId").toString(), QStringLiteral("builtin:ddd"));
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, "));
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1})
        QTest::keyClick(window, key);
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5, 24.1"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showCoordinateSearch")));
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.1, -12.5)).length() < 0.00001);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
}
