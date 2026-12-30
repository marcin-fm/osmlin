#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchTestSupport.h"
#include "SearchMapWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "settings/ApplicationProfiles.h"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLineF>
#include <QMetaObject>
#include <QPointF>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QSettings>
#include <QString>
#include <QTemporaryDir>
#include <QVariant>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <memory>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

namespace {
QString firstTitle(const MapSearch &model)
{
    return model.data(model.index(0), model.roleNames().key("placeTitle")).toString();
}

void checkCityExpansion(const QUrl &file)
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
    QCOMPARE(firstTitle(distant), QStringLiteral("Westbrook"));
    // The last expansion must still include the fixture from a high
    // latitude: a 32-bit tile-space diameter overflows well before it.
    distant.setCenter(QPointF(-70.46783, 80));
    distant.setQuery(QStringLiteral("Westbroo"));
    distant.setQuery(QStringLiteral("Westbrook"));
    QTRY_VERIFY(!distant.busy());
    QCOMPARE(distant.searchRadius(), 10000);
    for (const int radius : {20000, 60000, 120000, 360000, 720000, 2160000}) {
        QVERIFY(distant.canSearchMore());
        distant.searchMore();
        QTRY_VERIFY(!distant.busy());
        QCOMPARE(distant.searchRadius(), radius);
    }
    QVERIFY(!distant.canSearchMore());
    QVERIFY(distant.rowCount() > 0);
    QCOMPARE(firstTitle(distant), QStringLiteral("Westbrook"));
}

void enterAddress(QQuickWindow *window, QPointingDevice *touch, const QString &text)
{
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(CheckedTouch::tapControl(window, touch, query));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")) == query
                && query && query->hasActiveFocus());
    for (const auto character : text)
        QTest::keyClick(window, character.toLatin1());
}

void checkCityResultNavigation(QQuickWindow *window)
{
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(query);
    query->forceActiveFocus();
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(results->property("currentIndex").toInt(), 0);
    QTRY_VERIFY(results->property("currentItem").value<QQuickItem *>());
    QTRY_VERIFY(results->property("currentItem").value<QQuickItem *>()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(query->hasActiveFocus());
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
}
}

void StartupSearchScenariosTest::browsesOfflineAddressesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    checkCityExpansion(file);
    if (QTest::currentTestFailed())
        return;
    SearchMapWindow fixture;
    fixture.open(file, QPointF(-70.46783, 43.75258), &profiles);
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchAddress")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;

    auto *search = map->search();
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    search->setSettings(settings);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        return CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), name));
    };
    QVERIFY(tap(QStringLiteral("searchAddress")));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    QVERIFY(search->rowCount() <= 15);
    saveScreenshot(window, QStringLiteral("phone-search-address.png"));

    // A compact landscape viewport must let touch scroll the address choices
    // away and expose a complete settlement before it can be selected.
    window->resize(600, 320);
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    QTRY_VERIFY(results->height() > 40);
    const auto start = results->mapToScene(QPointF(results->width() / 2, results->height() - 12)).toPoint();
    const auto end = results->mapToScene(QPointF(results->width() / 2, 12)).toPoint();
    const auto before = results->property("contentY").toReal();
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(results->property("contentY").toReal() > before);
    const auto visibleRow = [window, results] {
        auto *row = sceneItem(window->contentItem(), QStringLiteral("searchResult"));
        if (!row || !row->isVisible())
            return false;
        return results->boundingRect().contains(row->mapRectToItem(results, row->boundingRect()));
    };
    QTRY_VERIFY(visibleRow());
    QCOMPARE(search->addressScope(), QString());
    saveScreenshot(window, QStringLiteral("landscape-search-settlements.png"));
    window->resize(390, 720);
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtBeginning"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchByCity")));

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
    QVERIFY(tap(QStringLiteral("addressCoordinateSearch")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))
                && sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))
                || !sceneItem(window->contentItem(), QStringLiteral("coordinateSearchFirst"))->isVisible());

    QVERIFY(tap(QStringLiteral("searchByPostcode")));
    QTRY_COMPARE(search->addressMode(), MapSearch::Postcode);
    QVERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    enterAddress(window, touch, QStringLiteral("WESTBROOK"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchMorePlaces"))
                && sceneItem(window->contentItem(), QStringLiteral("searchMorePlaces"))->isVisible());
    QVERIFY(tap(QStringLiteral("searchMorePlaces")));
    QCOMPARE(search->searchRadius(), 20000);
    QTRY_VERIFY(!search->busy());
    QCOMPARE(search->rowCount(), 0);
    saveScreenshot(window, QStringLiteral("phone-search-postcode-further.png"));
    QVERIFY(tap(QStringLiteral("backAddressScope")));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    QVERIFY(tap(QStringLiteral("searchByCity")));
    QTRY_COMPARE(search->addressMode(), MapSearch::City);
    search->setQuery(QStringLiteral("Westbrook"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(*search), QStringLiteral("Westbrook"));
    checkCityResultNavigation(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap(QStringLiteral("searchResult")));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Westbrook"));
    QCOMPARE(search->lastCityName(), QStringLiteral("Westbrook"));
    MapSearch reopened;
    reopened.setSettings(settings);
    QCOMPARE(reopened.lastCityName(), QStringLiteral("Westbrook"));
    const auto savedCity = settings.value(QStringLiteral("search/lastCity")).toMap();
    QCOMPARE(savedCity.value(QStringLiteral("name")).toString(), QStringLiteral("Westbrook"));
    QVERIFY(!savedCity.value(QStringLiteral("region")).toString().isEmpty());
    SearchLastCity remembered;
    QVERIFY(remembered.load(settings));
    const auto original = *remembered.city();
    QVERIFY(!remembered.remember({QStringLiteral("renamed"), original.region, original.id, QPointF(1, 2)}, &settings));
    QCOMPARE(remembered.city()->name, QStringLiteral("Westbrook"));
    QVERIFY(!remembered.remember({QStringLiteral("unknown"), {}, 42, QPointF(1, 2)}, &settings));
    QCOMPARE(settings.value(QStringLiteral("search/lastCity")).toMap(), savedCity);

    QVERIFY(tap(QStringLiteral("searchAddress")));
    QTRY_COMPARE(search->addressMode(), MapSearch::Address);
    QVERIFY(tap(QStringLiteral("searchLastCity")));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Westbrook"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    search->setQuery(QStringLiteral("Bridge Street"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(*search), QStringLiteral("Bridge Street"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    QVERIFY(tap(QStringLiteral("searchResult")));
    QTRY_COMPARE(search->addressScope(), QStringLiteral("Bridge Street"));
    search->setQuery(QStringLiteral("100"));
    QTRY_VERIFY(!search->busy());
    QCOMPARE(firstTitle(*search), QStringLiteral("100"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    saveScreenshot(window, QStringLiteral("phone-search-house.png"));
    QVERIFY(tap(QStringLiteral("searchResult")));
    const auto panel = [window] { return sceneItem(window->contentItem(), QStringLiteral("placePanel")); };
    QTRY_VERIFY(panel() && panel()->isVisible());
}


void StartupSearchScenariosTest::searchesFullOfflineAddressWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    SearchMapWindow fixture;
    fixture.open(file, QPointF(-70.46783, 43.75258));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    enterAddress(window, touch, QStringLiteral("100 BRIDGE STREET WESTBROOK"));
    if (QTest::currentTestFailed())
        return;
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
    QTRY_VERIFY(firstRow() && firstRow()->isVisible()
                && firstRow()->property("placeTitle").toString() == QStringLiteral("100"));
    saveScreenshot(window, QStringLiteral("phone-search-full-address.png"));
    auto *row = firstRow();
    QVERIFY(row);
    QCOMPARE(row->property("placeTitle").toString(), QStringLiteral("100"));
    const auto location = row->property("placeLocation").toPointF();
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    const auto panel = [window] { return sceneItem(window->contentItem(), QStringLiteral("placePanel")); };
    QTRY_VERIFY(panel() && panel()->isVisible());
    auto *addressPanel = panel();
    auto *mapPage = window->findChild<QObject *>(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    QSignalSpy notifications(mapPage, SIGNAL(notificationRequested(QString)));
    QVERIFY(notifications.isValid());
    QCOMPARE(addressPanel->property("placeAddress").toString(), QStringLiteral("100 Bridge Street, Westbrook"));
    QVERIFY(addressPanel->property("shareMessage").toString().contains(QStringLiteral("100 Bridge Street, Westbrook")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    const auto tapControl = [window, touch](const QString &name) {
        auto *control = sceneItem(window->contentItem(), name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        return !window->grabWindow().isNull()
            && CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), name));
    };
    QVERIFY(tapControl(QStringLiteral("sharePlace")));
    auto *shareDialog = window->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QVERIFY(shareDialog);
    QSignalSpy shareClosed(shareDialog, SIGNAL(closed()));
    QVERIFY(shareClosed.isValid());
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QVERIFY(tapControl(QStringLiteral("copyPlaceAddress")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("100 Bridge Street, Westbrook"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    auto *shareOpener = sceneItem(window->contentItem(), QStringLiteral("sharePlace"));
    QVERIFY(shareOpener);
    QSignalSpy shareClicked(shareOpener, SIGNAL(clicked()));
    QVERIFY(shareClicked.isValid());
    QTRY_COMPARE(shareClosed.count(), 1);
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.takeFirst().at(0).toString(), QStringLiteral("Copied to clipboard"));
    QVERIFY(tapControl(QStringLiteral("sharePlace")));
    QTRY_COMPARE(shareClicked.count(), 1);
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QVERIFY(tapControl(QStringLiteral("copyPlaceShareCoordinates")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("%1, %2")
        .arg(location.y(), 0, 'f', 6).arg(location.x(), 0, 'f', 6));
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.takeFirst().at(0).toString(), QStringLiteral("Copied to clipboard"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(shareClosed.count(), 2);
    QVERIFY(tapControl(QStringLiteral("sharePlace")));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    const auto geoLink = shareDialog->property("shareGeoUrl").toString();
    QVERIFY(geoLink.startsWith(QStringLiteral("geo:")));
    QVERIFY(tapControl(QStringLiteral("copyPlaceGeoLink")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), geoLink);
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(shareClosed.count(), 3);
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.takeFirst().at(0).toString(), QStringLiteral("Copied to clipboard"));
    QVERIFY(tapControl(QStringLiteral("sharePlace")));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    window->resize(580, 258);
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("sharePlaceScroll"));
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->height() > 0);
    auto *geoButton = sceneItem(window->contentItem(), QStringLiteral("copyPlaceGeoLink"));
    auto *mapButton = sceneItem(window->contentItem(), QStringLiteral("copyPlaceMapLink"));
    QVERIFY(geoButton && mapButton);
    geoButton->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(geoButton->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(mapButton->hasActiveFocus());
    QTRY_VERIFY(mapButton->mapToItem(scroll, {0, 0}).y() >= 0);
    QTRY_VERIFY(mapButton->mapToItem(scroll, {0, 0}).y() + mapButton->height() <= scroll->height());
    QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
    QTRY_VERIFY(geoButton->hasActiveFocus());
    QTRY_VERIFY(geoButton->mapToItem(scroll, {0, 0}).y() >= 0);
    QTRY_VERIFY(geoButton->mapToItem(scroll, {0, 0}).y() + geoButton->height() <= scroll->height());
    auto *flickable = qvariant_cast<QObject *>(scroll->property("contentItem"));
    QVERIFY(flickable);
    QVERIFY(flickable->setProperty("contentY", 0));
    saveScreenshot(window, QStringLiteral("share-landscape-initial.png"));
    const auto center = sceneCenter(scroll);
    const auto start = center + QPoint(0, int(scroll->height() / 3));
    const auto end = center - QPoint(0, int(scroll->height() / 3));
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("share-landscape-scrolled.png"));
    const auto mapLink = shareDialog->property("shareMapUrl").toString();
    auto *mapLinkButton = sceneItem(window->contentItem(), QStringLiteral("copyPlaceMapLink"));
    QVERIFY(mapLinkButton);
    QPointF visibleCenter;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(mapLinkButton, visibleCenter));
    const auto buttonTop = mapLinkButton->mapToItem(scroll, {0, 0}).y();
    QVERIFY(buttonTop >= 0 && buttonTop + mapLinkButton->height() <= scroll->height());
    QSignalSpy copied(shareDialog, SIGNAL(copyRequested(QString)));
    QVERIFY(copied.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, mapLinkButton));
    QTRY_COMPARE(copied.size(), 1);
    QCOMPARE(copied.takeFirst().at(0).toString(), mapLink);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), mapLink);
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(shareClosed.count(), 4);
    window->resize(640, 1000);
    QTRY_COMPARE(window->height(), 1000);
    QVERIFY(tapControl(QStringLiteral("sharePlace")));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QVERIFY(shareDialog->property("modal").toBool());
    auto *underlyingClose = sceneItem(window->contentItem(), QStringLiteral("closePlace"));
    QVERIFY(underlyingClose && underlyingClose->isVisible());
    QSignalSpy underlyingClicked(underlyingClose, SIGNAL(clicked()));
    QVERIFY(underlyingClicked.isValid());
    const QPoint closePosition = sceneCenter(underlyingClose);
    auto *popupItem = qvariant_cast<QQuickItem *>(shareDialog->property("contentItem"));
    QVERIFY(popupItem && popupItem->parentItem());
    auto *popupBounds = popupItem->parentItem();
    QVERIFY(!popupBounds->contains(popupBounds->mapFromScene(closePosition)));
    QVERIFY(underlyingClose->contains(underlyingClose->mapFromScene(closePosition)));
    saveScreenshot(window, QStringLiteral("share-modal-blocking.png"));
    QTest::touchEvent(window, touch).press(0, closePosition, window);
    QTest::touchEvent(window, touch).release(0, closePosition, window);
    QTest::qWait(300);
    QCOMPARE(underlyingClicked.count(), 0);
    QVERIFY(addressPanel->isVisible());
    if (shareDialog->property("opened").toBool())
        QVERIFY(QMetaObject::invokeMethod(shareDialog, "close"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(shareClosed.count(), 5);
    QTest::touchEvent(window, touch).press(0, closePosition, window);
    QTest::touchEvent(window, touch).release(0, closePosition, window);
    QTRY_COMPARE(underlyingClicked.count(), 1);
    QTRY_VERIFY(!addressPanel->isVisible());
}


void StartupSearchScenariosTest::searchesOfflinePostcodes()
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
