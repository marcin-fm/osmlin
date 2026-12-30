#include <OsmAndCore/QtExtensions.h>

#include "mapview/places/SavedPlaceSelectionTest.h"
#include "mapview/search/SearchTestSupport.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/poi/NativeSymbolMatcher.h"
#include "search/MapSearch.h"
#include "map/MapSession.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"
#include "editing/OsmNotes.h"
#include "search/poi-interpretation/PoiInterpretation.h"

#include <QClipboard>
#include <QAccessible>
#include <QLineF>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/IFavoriteLocation.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>
#include <QScopeGuard>
#include <mutex>

using namespace MapViewTestSupport;

void SavedPlaceSelectionTest::selectsVisibleFavoritesWithTouch()
{
    QTest::failOnWarning(QRegularExpression(
        QStringLiteral("WikipediaLanguagesDialog\\.qml:\\d+: TypeError: Cannot read property '(?:width|height)' of null")));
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
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    auto *touch = QTest::createTouchDevice();
    const auto filterId = map->search()->saveCustomFilter({}, QStringLiteral("Beer garden overlay"), {},
        {{QStringLiteral("sustenance"), QStringList{QStringLiteral("biergarten")}}});
    QVERIFY(!filterId.isEmpty());
    map->setPoiFilters({filterId});
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    const auto query = map->search()->poiQuery(filterId);
    QVERIFY(query.has_value());
    const auto tapPoint = sceneCenter(map);
    const auto localPoint = map->mapFromScene(tapPoint);
    const auto mapSize = map->size();
    const auto zoom = map->zoom();
    const auto azimuth = map->azimuth();
    struct Observation {
        std::mutex mutex;
        unsigned frame = 0;
        unsigned swapped = 0;
        bool matched = false;
        int candidates = 0;
    };
    const auto observation = std::make_shared<Observation>();
    map->m_renderObserver = [observation, localPoint, location, zoom, azimuth, query = *query]
                           (OsmAnd::IMapRenderer *renderer, qreal scale) {
        bool matched = false;
        int candidates = 0;
        if (renderer && renderer->getZoom() == zoom && renderer->getAzimuth() == azimuth) {
            const auto target = OsmAnd::Utilities::convert31ToLatLon(renderer->getFutureState().target31);
            if (QLineF(QPointF(target.longitude, target.latitude), location).length() < 0.00001) {
                const OsmAnd::PointI point(qRound(localPoint.x() * scale), qRound(localPoint.y() * scale));
                const auto winner = NativeSymbolMatcher::nearest(*renderer, point, scale, true, {}, {query});
                candidates = winner.amenities.size();
                if (winner.amenity) {
                    const auto position = OsmAnd::Utilities::convert31ToLatLon(winner.amenity->position31);
                    matched = QLineF(QPointF(position.longitude, position.latitude), location).length() < 0.00001
                        && winner.amenity->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false)
                               .contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive);
                }
            }
        }
        const std::lock_guard lock(observation->mutex);
        observation->matched = matched;
        observation->candidates = candidates;
        ++observation->frame;
    };
    const auto swapConnection = QObject::connect(window, &QQuickWindow::frameSwapped, window, [observation] {
        const std::lock_guard lock(observation->mutex);
        observation->swapped = observation->frame;
    }, Qt::DirectConnection);
    const auto cleanup = qScopeGuard([map, swapConnection] {
        map->m_renderObserver = {};
        QObject::disconnect(swapConnection);
    });
    const auto ready = [&] {
        bool observed;
        {
            const std::lock_guard lock(observation->mutex);
            observed = observation->frame && observation->swapped == observation->frame && observation->matched;
        }
        const bool current = observed && map->size() == mapSize && sceneCenter(map) == tapPoint
            && map->poiFilters() == QStringList{filterId} && map->poiCategories().isEmpty()
            && map->zoom() == zoom && map->azimuth() == azimuth
            && QLineF(map->center(), location).length() < 0.00001
            && layers->property("depth").toInt() == 1;
        if (!current)
            map->update();
        return current;
    };
    QTRY_VERIFY_WITH_TIMEOUT(ready(), 5000);
    {
        const std::lock_guard lock(observation->mutex);
        QCOMPARE(observation->candidates, 1);
    }
    QSignalSpy poiSelected(map, &MapView::poiSelected);
    QSignalSpy multiplePoisSelected(map, &MapView::multiplePoisSelected);
    QSignalSpy mapPointSelected(map, &MapView::mapPointSelected);
    const auto timedTap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window).commit();
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, point, window).commit();
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    };
    timedTap(tapPoint);
    QTRY_VERIFY_WITH_TIMEOUT(!poiSelected.isEmpty(), 5000);
    QCOMPARE(poiSelected.size(), 1);
    QVERIFY(multiplePoisSelected.isEmpty());
    QTRY_VERIFY(panel->isVisible());
    auto *placeName = sceneItem(panel, QStringLiteral("placeName"));
    QVERIFY(placeName);
    const auto name = placeName->property("text").toString();
    const auto description = name + QStringLiteral(" / ") + panel->property("detail").toString();
    QVERIFY2(name.contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive), qPrintable(description));
    QVERIFY(QLineF(panel->property("location").toPointF(), location).length() < 0.00005);
    saveScreenshot(window, QStringLiteral("phone-map-poi.png"));

    auto *markerClose = sceneItem(panel, QStringLiteral("closePlace"));
    QVERIFY(markerClose);
    const auto poiOrigin = poiSelected.first().at(4).toMap().value(QStringLiteral("markerOrigin")).toString();
    QVERIFY(!poiOrigin.isEmpty());
    timedTap(sceneCenter(markerClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markers.addPoi(QStringLiteral("Source marker"), location, poiOrigin));
    map->setMarkers(&markers);
    QVERIFY(panel->setProperty("markers", QVariant::fromValue(&markers)));
    QTest::qWait(1000);
    poiSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(poiSelected.size(), 1, 5000);
    QVERIFY(multiplePoisSelected.isEmpty());
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("markerIdentity").toString(), markers.activeMarkers().first().id);
    const auto sourceMarkerId = markers.activeMarkers().first().id;
    QVERIFY(QMetaObject::invokeMethod(panel, "markerRequested"));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QCOMPARE(markers.activeMarkers().size(), 0);
    QVERIFY(markers.setPassedById(sourceMarkerId, false));
    timedTap(tapPoint);
    QTRY_VERIFY(panel->property("opened").toBool());
    timedTap(sceneCenter(markerClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QVERIFY(markers.addPoi(QStringLiteral("Second source marker"), location, poiOrigin));
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    const auto duplicateSourceChoices = multiplePoisSelected.constFirst().constFirst().toList();
    QCOMPARE(duplicateSourceChoices.size(), 3);
    auto *sourceChooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(sourceChooser);
    QVERIFY(QMetaObject::invokeMethod(sourceChooser, "reject"));
    QTRY_VERIFY(!sourceChooser->property("visible").toBool());
    QVERIFY(markers.remove(0));
    QVERIFY(markers.add(QStringLiteral("Independent marker"), location));
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    poiSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    const auto mergedChoices = multiplePoisSelected.constFirst().constFirst().toList();
    QCOMPARE(mergedChoices.size(), 2);
    int mergedAction = -1;
    for (const auto &choice : mergedChoices) {
        const auto candidate = choice.toMap();
        if (candidate.value(QStringLiteral("osmPoi")).toMap().value(QStringLiteral("markerIdentity")).toString()
            == sourceMarkerId)
            mergedAction = candidate.value(QStringLiteral("actionIndex")).toInt();
    }
    QVERIFY(mergedAction >= 0);
    MapMarkers staleReplacement(directory.filePath(QStringLiteral("stale-replacement.json")));
    map->setMarkers(&staleReplacement);
    map->activateMapChoice(mergedAction);
    QVERIFY(poiSelected.isEmpty());
    map->setMarkers(&markers);
    QVERIFY(markers.setPassedById(sourceMarkerId, true));
    map->activateMapChoice(mergedAction);
    QVERIFY(poiSelected.isEmpty());
    auto *staleChooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(staleChooser);
    QVERIFY(QMetaObject::invokeMethod(staleChooser, "reject"));
    QTRY_VERIFY(!staleChooser->property("visible").toBool());
    QVERIFY(markers.setPassedById(sourceMarkerId, false));
    QVERIFY(markers.remove(1));
    QVERIFY(markers.remove(0));
    const QPointF markerLocation = location + QPointF(0.00001, 0);
    QVERIFY(markers.add(QStringLiteral("Touch marker"), markerLocation));
    map->setMarkers(&markers);
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    QSignalSpy markerSelected(map, &MapView::mapMarkerSelected);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    const auto markerChoices = multiplePoisSelected.constFirst().constFirst().toList();
    int markerAction = -1;
    for (const auto &choice : markerChoices) {
        const auto candidate = choice.toMap();
        if (candidate.value(QStringLiteral("name")).toString() == QStringLiteral("Touch marker"))
            markerAction = candidate.value(QStringLiteral("actionIndex")).toInt();
    }
    QVERIFY(markerAction >= 0);
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Touch marker — Map marker")));
    MapMarkers replacementMarkers(directory.filePath(QStringLiteral("replacement-markers.json")));
    QVERIFY(replacementMarkers.add(QStringLiteral("Touch marker"), markerLocation));
    QCOMPARE(markers.activeMarkers().size(), 1);
    map->setMarkers(&replacementMarkers);
    map->activateMapChoice(markerAction);
    QVERIFY(markerSelected.isEmpty());
    map->setMarkers(&markers);
    QVERIFY(markers.setPassed(0, true));
    map->activateMapChoice(markerAction);
    QVERIFY(markerSelected.isEmpty());
    auto *markerChooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(markerChooser);
    QVERIFY(QMetaObject::invokeMethod(markerChooser, "reject"));
    QTRY_VERIFY(!markerChooser->property("visible").toBool());
    QVERIFY(markers.remove(0));
    QVERIFY(markers.add(QStringLiteral("Touch marker"), markerLocation));
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    auto *markerChoice = visibleItemWithText(window, QStringLiteral("Touch marker — Map marker"));
    QVERIFY(markerChoice);
    timedTap(sceneCenter(markerChoice));
    QTRY_COMPARE(markerSelected.size(), 1);
    QCOMPARE(markerSelected.constFirst().at(1).toString(), QStringLiteral("Touch marker"));
    QCOMPARE(markerSelected.constFirst().at(2).toString(), markers.activeMarkers().constFirst().id);
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("markerIdentity").toString(), markers.activeMarkers().constFirst().id);
    markerClose = sceneItem(panel, QStringLiteral("closePlace"));
    QVERIFY(markerClose);
    timedTap(sceneCenter(markerClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    map->setMarkers(nullptr);

    const auto duplicatePath = directory.filePath(QStringLiteral("favorite-duplicates.gpx"));
    QFile duplicateFile(duplicatePath);
    QVERIFY(duplicateFile.open(QIODevice::WriteOnly));
    const auto duplicatePoint = QStringLiteral("<wpt lat=\"%1\" lon=\"%2\"><name>Duplicate</name><type>Same</type></wpt>")
                                    .arg(location.y(), 0, 'g', 16).arg(location.x(), 0, 'g', 16);
    duplicateFile.write((QStringLiteral("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\">")
                         + duplicatePoint + duplicatePoint + QStringLiteral("</gpx>")).toUtf8());
    duplicateFile.close();
    Favorites duplicateFavorites(duplicatePath);
    QCOMPARE(duplicateFavorites.rowCount(), 2);
    map->setFavorites(&duplicateFavorites);
    map->setShowFavorites(true);
    auto *importClose = sceneItem(panel, QStringLiteral("closePlace"));
    QVERIFY(importClose);
    timedTap(sceneCenter(importClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Duplicate — Favorite 1 — Same")));
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Duplicate — Favorite 2 — Same")));
    auto *importChooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(importChooser);
    QSignalSpy chooserClosed(importChooser, SIGNAL(closed()));
    QVERIFY(chooserClosed.isValid());
    QVERIFY(QMetaObject::invokeMethod(importChooser, "reject"));
    QTRY_VERIFY(!importChooser->property("opened").toBool());
    QVERIFY(!map->activateFavoriteChoice(1));
    QVERIFY(!panel->property("opened").toBool());
    QTRY_VERIFY(!importChooser->property("visible").toBool());
    QTRY_COMPARE(chooserClosed.size(), 1);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 2, 5000);
    auto *importSecond = visibleItemWithText(window, QStringLiteral("Duplicate — Favorite 2 — Same"));
    QVERIFY(importSecond);
    const auto selectedImport = map->m_favoriteChoices.at(1);
    QVERIFY(selectedImport == map->m_choiceFavorites->getFavoriteLocations().at(1));
    bool queuedActivation = true;
    QMetaObject::invokeMethod(map, [map, &queuedActivation] {
        queuedActivation = map->activateFavoriteChoice(1);
    }, Qt::QueuedConnection);
    selectedImport->setTitle(QStringLiteral("Changed after selection"));
    QCoreApplication::processEvents();
    QVERIFY(!queuedActivation);
    QVERIFY(!panel->property("opened").toBool());
    selectedImport->setTitle(QStringLiteral("Duplicate"));
    QVERIFY(QMetaObject::invokeMethod(importChooser, "reject"));
    QTRY_VERIFY(!importChooser->property("visible").toBool());
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 3, 5000);
    queuedActivation = true;
    QMetaObject::invokeMethod(map, [map, &queuedActivation] {
        queuedActivation = map->activateFavoriteChoice(1);
    }, Qt::QueuedConnection);
    const auto importSnapshot = std::const_pointer_cast<OsmAnd::IFavoriteLocationsCollection>(map->m_choiceFavorites);
    const auto importReplacement = importSnapshot->copyFavoriteLocation(selectedImport);
    QVERIFY(importSnapshot->removeFavoriteLocation(selectedImport));
    importSnapshot->addFavoriteLocation(importReplacement);
    QCoreApplication::processEvents();
    QVERIFY(!queuedActivation);
    QVERIFY(!panel->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(importChooser, "reject"));
    QTRY_VERIFY(!importChooser->property("opened").toBool());
    QTRY_VERIFY(!importChooser->property("visible").toBool());
    map->setShowFavorites(false);
    map->setShowFavorites(true);
    QTest::qWait(1000);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 4, 5000);
    importSecond = visibleItemWithText(window, QStringLiteral("Duplicate — Favorite 2 — Same"));
    QVERIFY(importSecond);
    timedTap(sceneCenter(importSecond));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("Duplicate"));
    QVERIFY(panel->property("saved").toBool());
    QVERIFY(!map->activateFavoriteChoice(1));
    importClose = sceneItem(panel, QStringLiteral("closePlace"));
    QVERIFY(importClose);
    timedTap(sceneCenter(importClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    QTest::keyClick(window, Qt::Key_Escape);
    QVERIFY(!map->activateFavoriteChoice(1));
    QTRY_VERIFY(!importChooser->property("opened").toBool());
    QTRY_VERIFY(!importChooser->property("visible").toBool());
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 2, 5000);
    QTest::qWait(500);
    QVERIFY(importChooser->property("opened").toBool());
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Duplicate — Favorite 2 — Same")));
    QVERIFY(QMetaObject::invokeMethod(importChooser, "reject"));
    QVERIFY(!map->activateFavoriteChoice(1));
    QTRY_VERIFY(!importChooser->property("opened").toBool());

    Favorites favorites(directory.filePath(QStringLiteral("favorite-pick.gpx")));
    QVERIFY(favorites.addFavorite(name, QStringLiteral("Group One"), location,
                                  QStringLiteral("First description"), QStringLiteral("First address"), {}));
    QVERIFY(favorites.addFavorite(name, QStringLiteral("Group Two"), location,
                                  QStringLiteral("Second description"), QStringLiteral("Second address"), {}));
    map->setFavorites(&favorites);
    map->setShowFavorites(true);
    QVERIFY(markers.add(QStringLiteral("On favorite"), location + QPointF(0.000005, 0)));
    QVERIFY(markers.add(QStringLiteral("Outside tolerance"), location + QPointF(0.000011, 0)));
    map->setMarkers(&markers);
    auto *duplicateClose = static_cast<QQuickItem *>(nullptr);
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    const auto duplicateChoices = multiplePoisSelected.first().first().toList();
    QCOMPARE(duplicateChoices.size(), 4);
    bool foundOutside = false;
    for (const auto &candidate : duplicateChoices)
    {
        const auto name = candidate.toMap().value(QStringLiteral("name")).toString();
        QVERIFY(name != QStringLiteral("On favorite"));
        foundOutside |= name == QStringLiteral("Outside tolerance");
    }
    QVERIFY(foundOutside);
    map->setMarkers(nullptr);
    QVariantMap firstDetails;
    QVariantMap secondDetails;
    for (const auto &candidate : duplicateChoices) {
        const auto details = candidate.toMap();
        if (details.value(QStringLiteral("address")).toString() == QStringLiteral("First address"))
            firstDetails = details;
        if (details.value(QStringLiteral("address")).toString() == QStringLiteral("Second address"))
            secondDetails = details;
    }
    QVERIFY(!firstDetails.isEmpty());
    QVERIFY(!secondDetails.isEmpty());
    const auto firstIndex = firstDetails.value(QStringLiteral("favoriteIndex")).toInt();
    const auto secondIndex = secondDetails.value(QStringLiteral("favoriteIndex")).toInt();
    QVERIFY(firstIndex != secondIndex);
    const auto firstLabel = name + QStringLiteral(" — Favorite %1 — Group One — First address").arg(firstIndex + 1);
    const auto secondLabel = name + QStringLiteral(" — Favorite %1 — Group Two — Second address").arg(secondIndex + 1);
    QQuickItem *firstChoice = nullptr;
    QQuickItem *secondChoice = nullptr;
    QTRY_VERIFY((firstChoice = visibleItemWithText(window, firstLabel)));
    QTRY_VERIFY((secondChoice = visibleItemWithText(window, secondLabel)));
    QVERIFY(firstChoice != secondChoice);
    auto *firstAccessible = QAccessible::queryAccessibleInterface(firstChoice);
    auto *secondAccessible = QAccessible::queryAccessibleInterface(secondChoice);
    QVERIFY(firstAccessible);
    QVERIFY(secondAccessible);
    QCOMPARE(firstAccessible->text(QAccessible::Name), firstLabel);
    QCOMPARE(secondAccessible->text(QAccessible::Name), secondLabel);
    auto *duplicateChooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(duplicateChooser);
    const auto snapshot = map->m_favoriteLocations;
    const auto favoriteObjects = snapshot->getFavoriteLocations();
    QCOMPARE(favoriteObjects.size(), 2);
    const auto secondFavorite = favoriteObjects.at(secondIndex);
    QCOMPARE(secondFavorite->getAddress(), QStringLiteral("Second address"));
    secondFavorite->setIsHidden(true);
    timedTap(sceneCenter(secondChoice));
    QTRY_VERIFY(!duplicateChooser->property("opened").toBool());
    QVERIFY(!panel->property("opened").toBool());
    secondFavorite->setIsHidden(false);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 2, 5000);
    QTRY_VERIFY((secondChoice = visibleItemWithText(window, secondLabel)));
    const auto mutableSnapshot = std::const_pointer_cast<OsmAnd::IFavoriteLocationsCollection>(snapshot);
    const auto replacement = mutableSnapshot->copyFavoriteLocation(secondFavorite);
    QVERIFY(mutableSnapshot->removeFavoriteLocation(secondFavorite));
    mutableSnapshot->addFavoriteLocation(replacement);
    timedTap(sceneCenter(secondChoice));
    QTRY_VERIFY(!duplicateChooser->property("opened").toBool());
    QVERIFY(!panel->property("opened").toBool());
    map->setShowFavorites(false);
    map->setShowFavorites(true);
    QTest::qWait(1000);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 3, 5000);
    const auto refreshedChoices = multiplePoisSelected.last().first().toList();
    QVariantMap refreshedSecond;
    for (const auto &candidate : refreshedChoices) {
        const auto details = candidate.toMap();
        if (details.value(QStringLiteral("address")).toString() == QStringLiteral("Second address"))
            refreshedSecond = details;
    }
    QVERIFY(!refreshedSecond.isEmpty());
    const auto refreshedSecondLabel = name + QStringLiteral(" — Favorite %1 — Group Two — Second address")
        .arg(refreshedSecond.value(QStringLiteral("favoriteIndex")).toInt() + 1);
    QTRY_VERIFY((secondChoice = visibleItemWithText(window, refreshedSecondLabel)));
    timedTap(sceneCenter(secondChoice));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), name);
    QCOMPARE(panel->property("placeAddress").toString(), QStringLiteral("Second address"));
    QVERIFY(panel->property("saved").toBool());
    duplicateClose = sceneItem(panel, QStringLiteral("closePlace"));
    QVERIFY(duplicateClose);
    timedTap(sceneCenter(duplicateClose));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QVERIFY(favorites.remove(1));
    QVERIFY(favorites.remove(0));
    QVERIFY(favorites.addFavorite(QStringLiteral("Timed favorite"), QStringLiteral("Test"), location,
                                  QStringLiteral("Favorite description"), QStringLiteral("Favorite address"), {}));
    map->setFavorites(&favorites);
    map->setShowFavorites(true);
    if (panel->property("opened").toBool()) {
        QQuickItem *closePlace = nullptr;
        QTRY_VERIFY((closePlace = sceneItem(panel, QStringLiteral("closePlace"))) && closePlace->isVisible());
        timedTap(sceneCenter(closePlace));
    }
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTest::qWait(1000);
    poiSelected.clear();
    multiplePoisSelected.clear();
    mapPointSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    QVERIFY(poiSelected.isEmpty());
    QCOMPARE(mapPointSelected.size(), 0);
    QVERIFY(!panel->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-favorite-poi-chooser.png"));
    const auto choices = multiplePoisSelected.first().first().toList();
    bool foundFavorite = false;
    bool foundPoi = false;
    QString poiChoiceText;
    for (const auto &value : choices) {
        const auto choice = value.toMap();
        foundFavorite |= choice.value(QStringLiteral("favorite")).toBool()
            && choice.value(QStringLiteral("name")).toString() == QStringLiteral("Timed favorite")
            && choice.value(QStringLiteral("location")).toPointF() == location;
        foundPoi |= choice.value(QStringLiteral("name")).toString().contains(QStringLiteral("Biergarten"),
                                                                                Qt::CaseInsensitive);
        if (!choice.value(QStringLiteral("favorite")).toBool()) {
            poiChoiceText = choice.value(QStringLiteral("name")).toString();
            const auto category = choice.value(QStringLiteral("category")).toString();
            if (!category.isEmpty())
                poiChoiceText += QStringLiteral(" — ") + category;
        }
    }
    QVERIFY(foundFavorite);
    QVERIFY(foundPoi);
    auto *chooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(chooser);
    QVERIFY(QMetaObject::invokeMethod(chooser, "reject"));
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QTest::qWait(500);
    QVERIFY(!map->activateFavoriteChoice(0));
    QVERIFY(!panel->property("opened").toBool());
    QCOMPARE(mapPointSelected.size(), 0);
    QVERIFY(poiSelected.isEmpty());
    QSignalSpy openedChanged(panel, SIGNAL(openedChanged()));
    QVERIFY(openedChanged.isValid());
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 2, 5000);
    QQuickItem *favoriteChoice = nullptr;
    QTRY_VERIFY((favoriteChoice = visibleItemWithText(window, QStringLiteral("Timed favorite — Favorite 1 — Test — Favorite address"))));
    timedTap(sceneCenter(favoriteChoice));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("Timed favorite"));
    QVERIFY(panel->property("saved").toBool());
    QCOMPARE(panel->property("placeAddress").toString(), QStringLiteral("Favorite address"));
    QCOMPARE(openedChanged.size(), 1);
    saveScreenshot(window, QStringLiteral("phone-favorite-choice.png"));
    QQuickItem *closePlace = nullptr;
    QTRY_VERIFY((closePlace = sceneItem(panel, QStringLiteral("closePlace"))) && closePlace->isVisible());
    timedTap(sceneCenter(closePlace));
    QTRY_VERIFY(!panel->property("opened").toBool());
    openedChanged.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 3, 5000);
    QQuickItem *poiChoice = nullptr;
    QTRY_VERIFY((poiChoice = visibleItemWithText(window, poiChoiceText)));
    timedTap(sceneCenter(poiChoice));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), name);
    QVERIFY(!panel->property("saved").toBool());
    QCOMPARE(openedChanged.size(), 1);

    QTRY_VERIFY((closePlace = sceneItem(panel, QStringLiteral("closePlace"))) && closePlace->isVisible());
    timedTap(sceneCenter(closePlace));
    QTRY_VERIFY(!panel->property("opened").toBool());
    map->setPoiFilters({});
    QTRY_VERIFY(map->poiFilters().isEmpty());
    QTest::qWait(1000);
    QSignalSpy favoriteSelected(map, &MapView::favoriteSelected);
    QVERIFY(favoriteSelected.isValid());
    openedChanged.clear();
    mapPointSelected.clear();
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(favoriteSelected.size(), 1, 5000);
    QCOMPARE(favoriteSelected.first().at(1).toString(), QStringLiteral("Timed favorite"));
    QCOMPARE(mapPointSelected.size(), 0);
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("Timed favorite"));
    QVERIFY(panel->property("saved").toBool());
    QCOMPARE(openedChanged.size(), 1);
    saveScreenshot(window, QStringLiteral("phone-favorite-standalone.png"));

    QTRY_VERIFY((closePlace = sceneItem(panel, QStringLiteral("closePlace"))) && closePlace->isVisible());
    timedTap(sceneCenter(closePlace));
    QTRY_VERIFY(!panel->property("opened").toBool());
    map->setShowFavorites(false);
    QTRY_VERIFY(!map->showFavorites());
    QTest::qWait(1000);
    favoriteSelected.clear();
    multiplePoisSelected.clear();
    timedTap(tapPoint);
    QCOMPARE(favoriteSelected.size(), 0);
    QCOMPARE(multiplePoisSelected.size(), 0);
    QVERIFY(!panel->property("opened").toBool());
    map->setShowFavorites(true);
    QVERIFY(favorites.editGroup(QStringLiteral("Test"), QStringLiteral("Test"),
                                favorites.groupColor(QStringLiteral("Test")).name(), false, false));
    QVERIFY(!favorites.groupVisible(QStringLiteral("Test")));
    QTest::qWait(1000);
    timedTap(tapPoint);
    QCOMPARE(favoriteSelected.size(), 0);
    QCOMPARE(multiplePoisSelected.size(), 0);
    QCOMPARE(mapPointSelected.size(), 0);
    QVERIFY(!panel->property("opened").toBool());
    map->setFavorites(nullptr);

    // Two notes on the same layer must both reach the chooser, not just
    // whichever note happened to be nearest.
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings);
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("First note")));
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Second note")));
    map->setOsmNotes(&notes);
    map->showPlace(location);
    map->clearSelectedPlace();
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    QTest::qWait(1000);
    multiplePoisSelected.clear();
    QSignalSpy noteSelected(map, &MapView::osmNoteSelected);
    timedTap(tapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(multiplePoisSelected.size(), 1, 5000);
    const auto noteChoices = multiplePoisSelected.first().first().toList();
    QCOMPARE(noteChoices.size(), 2);
    QSet<QString> noteNames;
    for (const auto &choice : noteChoices)
        noteNames.insert(choice.toMap().value(QStringLiteral("name")).toString());
    QCOMPARE(noteNames, QSet<QString>({QStringLiteral("-2"), QStringLiteral("-3")}));
    QQuickItem *secondNote = nullptr;
    QTRY_VERIFY((secondNote = visibleItemWithText(window, QStringLiteral("-3 — OSM note"))));
    timedTap(sceneCenter(secondNote));
    QTRY_COMPARE(noteSelected.size(), 1);
    QCOMPARE(noteSelected.first().first().toString(), QStringLiteral("-3"));
    map->setOsmNotes(nullptr);
}
