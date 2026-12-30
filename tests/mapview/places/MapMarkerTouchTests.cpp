#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "location/MapLocation.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"

#include <QAccessible>
#include <QClipboard>
#include <QColor>
#include <QGuiApplication>
#include <QImage>
#include <QLineF>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <QUrl>
#include <QVariant>
#include <cmath>

using namespace MapViewTestSupport;

void MapMarkerTest::closesMarkerActionsOnScroll()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    for (int i = 0; i < 26; ++i)
        QVERIFY(markers.add(QStringLiteral("Sample %1").arg(i, 2, 10, QLatin1Char('0')), {i * .001, i * .001}));
    const auto original = markers.activeMarkers();
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("markers"), QVariant::fromValue(&markers)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("markersAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *list = sceneItem(window->contentItem(), QStringLiteral("mapMarkersList"));
    QVERIFY(list);
    auto *touch = QTest::createTouchDevice();
    auto *entry = sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry"));
    QVERIFY(entry);
    auto *button = sceneItem(entry, QStringLiteral("markerActions"));
    QVERIFY(button);
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    auto *menu = entry->findChild<QObject *>(QStringLiteral("markerRowMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *oldRemove = sceneItem(window->contentItem(), QStringLiteral("removeMarkerAction"));
    QVERIFY(oldRemove);
    const QPoint stalePosition = sceneCenter(oldRemove);
    const auto y = list->property("contentY").toReal();
    const QPoint start = list->mapToScene(QPointF(list->width() * .5, list->height() * .8)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 12; ++step) {
        QTest::touchEvent(window, touch).move(0, start - QPoint(0, step * 12), window);
        QTest::qWait(15);
    }
    QTest::touchEvent(window, touch).release(0, start - QPoint(0, 144), window);
    QTRY_VERIFY(list->property("contentY").toReal() != y);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTest::touchEvent(window, touch).press(0, stalePosition, window);
    QTest::touchEvent(window, touch).release(0, stalePosition, window);
    QCOMPARE(markers.activeMarkers(), original);
    auto *page = sceneItem(window->contentItem(), QStringLiteral("markersPage"));
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("markersPage")));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("markersAction")), "trigger"));
    QTRY_VERIFY(layersReady(window));
    list = sceneItem(window->contentItem(), QStringLiteral("mapMarkersList"));
    QVERIFY(list);
    list->setProperty("contentY", y);
    QTRY_VERIFY(qAbs(list->property("contentY").toReal() - y) < 1);
    entry = sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry"));
    QVERIFY(entry);
    const auto selectedId = entry->property("markerId").toString();
    button = sceneItem(entry, QStringLiteral("markerActions"));
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    menu = entry->findChild<QObject *>(QStringLiteral("markerRowMenu"));
    QTRY_VERIFY(menu && menu->property("opened").toBool());
    auto *remove = sceneItem(window->contentItem(), QStringLiteral("removeMarkerAction"));
    QVERIFY(remove);
    QVERIFY(CheckedTouch::tapControl(window, touch, remove));
    QTRY_COMPARE(markers.activeMarkers().size(), original.size() - 1);
    for (const auto &marker : markers.activeMarkers())
        QVERIFY(marker.id != selectedId);
    for (const auto &marker : original)
        if (marker.id != selectedId)
            QVERIFY(markers.activeMarkers().contains(marker));
}

namespace {
struct MarkerFrames
{
    QQuickWindow *window;

    auto matchingPinPixels(const QImage &image, const QRect &area) const
    {
        if (image.isNull())
            return -1;
        const auto color = MapMarkers::color(0);
        const QRect clippedArea = area.intersected(image.rect());
        if (clippedArea.isEmpty())
            return -1;
        int pixels = 0;
        for (int y = clippedArea.top(); y <= clippedArea.bottom(); y += 2) {
            for (int x = clippedArea.left(); x <= clippedArea.right(); x += 2) {
                const auto pixel = image.pixelColor(x, y);
                if (std::abs(pixel.red() - color.red()) < 5
                    && std::abs(pixel.green() - color.green()) < 5
                    && std::abs(pixel.blue() - color.blue()) < 5)
                    ++pixels;
            }
        }
        return pixels;
    }

    auto mapCrop(const QImage &frame) const
    {
        return frame.copy(frame.width() / 4, frame.height() / 4,
                          frame.width() / 2, frame.height() / 2);
    }

    auto pinArea(const QPoint &anchor, qreal scale) const
    {
        // The colored head of the 32x40 pointed artwork is above its anchor.
        // Restrict the crop to that side so the old inverted alignment fails.
        const int halfWidth = qCeil(16 * scale) + 2;
        const QPoint pixelAnchor = anchor * scale;
        const int top = pixelAnchor.y() - qCeil(38 * scale) - 2;
        const int bottom = pixelAnchor.y() - qCeil(8 * scale);
        return QRect(QPoint(pixelAnchor.x() - halfWidth, top),
                     QPoint(pixelAnchor.x() + halfWidth, bottom));
    }

    auto frameMatchesWindow(const QImage &frame) const
    {
        const qreal scale = frame.devicePixelRatio();
        return !frame.isNull() && scale > 0
            && qAbs(frame.width() - qRound(window->width() * scale)) <= 1
            && qAbs(frame.height() - qRound(window->height() * scale)) <= 1;
    }

    bool hasCleanBaseline() const
    {
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto frame = window->grabWindow();
            const auto crop = mapCrop(frame);
            if (frameMatchesWindow(frame) && hasMapDetail(crop)
                && matchingPinPixels(crop, crop.rect()) < 8) {
                return true;
            }
            QTest::qWait(100);
        }
        return false;
    }

    template<class Stable>
    bool showsPin(const QPoint &position, const Stable &cameraStable) const
    {
        int stablePinFrames = 0;
        for (int attempt = 0; attempt < 100 && stablePinFrames < 3; ++attempt) {
            const auto frame = window->grabWindow();
            const auto crop = mapCrop(frame);
            const auto area = pinArea(position, frame.devicePixelRatio());
            if (frameMatchesWindow(frame) && frame.rect().contains(area)
                && hasMapDetail(crop) && cameraStable()
                && matchingPinPixels(frame, area) >= 8) {
                ++stablePinFrames;
            } else {
                stablePinFrames = 0;
            }
            if (stablePinFrames < 3)
                QTest::qWait(100);
        }
        return stablePinFrames >= 3;
    }
};
}

void MapMarkerTest::savedFavoriteCoordinatesRemainReachable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(favorites.add(QStringLiteral("Sample 02"), QStringLiteral("Trips"), {0.002, 0.002}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window, "openMyPlaces", Q_ARG(QVariant, QVariant(1))));
    QTRY_VERIFY(layersReady(window));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("myPlacesPage"))));
    QVERIFY(QMetaObject::invokeMethod(page, "placeChosen", Q_ARG(QPointF, QPointF(0.002, 0.002)),
                                     Q_ARG(QString, QStringLiteral("Sample 02")),
                                     Q_ARG(QString, QStringLiteral("Trips")), Q_ARG(QString, QString())));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QTRY_VERIFY(panel && panel->isVisible());
    QVERIFY(waitForFramePresentation(window));
    QTest::qWait(500);
    window->resize(580, 258);
    QTRY_COMPARE(window->width(), 580);
    QTest::qWait(500);
    auto *details = sceneItem(window->contentItem(), QStringLiteral("placeDetailsScroll"));
    auto *coordinates = sceneItem(window->contentItem(), QStringLiteral("togglePlaceCoordinates"));
    QVERIFY(details && coordinates);
    auto *touch = QTest::createTouchDevice();
    for (int attempt = 0; attempt < 8 && !details->property("atYEnd").toBool(); ++attempt) {
        const QPoint start = details->mapToScene({details->width() * 0.6, details->height() - 12}).toPoint();
        const int distance = qRound(details->height() * 0.7);
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, start - QPoint(0, distance * step / 10), window);
        }
        QTest::touchEvent(window, touch).release(0, start - QPoint(0, distance), window);
        QTRY_VERIFY(!details->property("moving").toBool());
    }
    QVERIFY(details->property("atYEnd").toBool());
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(coordinates, center));
    QVERIFY(CheckedTouch::tapControl(window, touch, coordinates));
    QTRY_VERIFY(panel->property("coordinatesExpanded").toBool());
}

void MapMarkerTest::compactPlaceCoordinatesRemainReachable()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 580}, {QStringLiteral("height"), 258}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *panel = item("placePanel");
    QVERIFY(panel);
    const QPoint selection(280, 80);
    QTest::touchEvent(window, touch).press(0, selection, window);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, selection, window);
    auto *details = item("placeDetailsScroll");
    auto *coordinates = item("togglePlaceCoordinates");
    QVERIFY(details && coordinates);
    const auto swipeToEnd = [&] {
        for (int attempt = 0; attempt < 8 && !details->property("atYEnd").toBool(); ++attempt) {
            const QPoint start = details->mapToScene({details->width() * 0.6, details->height() - 12}).toPoint();
            const int distance = qRound(details->height() * 0.7);
            QTest::touchEvent(window, touch).press(0, start, window);
            for (int step = 1; step <= 10; ++step) {
                QTest::qWait(25);
                QTest::touchEvent(window, touch).move(0, start - QPoint(0, distance * step / 10), window);
            }
            QTest::touchEvent(window, touch).release(0, start - QPoint(0, distance), window);
            QTRY_VERIFY(!details->property("moving").toBool());
        }
        QVERIFY(details->property("atYEnd").toBool());
    };
    swipeToEnd();
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(coordinates, center));
    QVERIFY(CheckedTouch::tapControl(window, touch, coordinates));
    QTRY_VERIFY(panel->property("coordinatesExpanded").toBool());
    QTRY_VERIFY(details->property("contentHeight").toReal() > details->height());
    QTest::qWait(250);
    swipeToEnd();
    auto *link = item("copyPlaceCoordinatesMapLink");
    QVERIFY(link && CheckedTouch::centerVisibleThroughClips(link, center));
    window->resize(360, 580);
    QTRY_COMPARE(window->width(), 360);
    QTRY_VERIFY(panel->property("compactLayout").toBool());
    QTRY_VERIFY(!details->property("moving").toBool());
    swipeToEnd();
    QVERIFY(CheckedTouch::centerVisibleThroughClips(link, center));
    window->resize(580, 258);
    QTRY_COMPARE(window->width(), 580);
    map->poiSelected(QPointF(24.16, 56.92), QStringLiteral("Library"), QStringLiteral("Books"), true,
                     {{QStringLiteral("id"), QStringLiteral("synthetic-poi")}});
    QTRY_VERIFY(panel->property("wikipedia").toBool());
    auto *wikipedia = item("readWikipedia");
    QTRY_VERIFY(wikipedia && wikipedia->isVisible());
    QTest::qWait(250);
    swipeToEnd();
    QVERIFY(CheckedTouch::centerVisibleThroughClips(wikipedia, center));
    QSignalSpy action(panel, SIGNAL(wikipediaRequested()));
    QVERIFY(action.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, wikipedia));
    QTRY_COMPARE(action.size(), 1);
    map->mapPointSelected(QPointF(24.17, 56.92));
    QTRY_VERIFY(!panel->property("wikipedia").toBool());
    QTRY_VERIFY(!wikipedia->isVisible());
    window->resize(1090, 710);
    QTRY_VERIFY(!panel->property("compactLayout").toBool());
    QTRY_VERIFY(item("copyPlace") && item("copyPlace")->isVisible());
}

void MapMarkerTest::scrollsPlaceCoordinatesWithoutPanningMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const QPoint selection(176, 270);
    auto *panel = item("placePanel");
    QVERIFY(panel && !panel->isVisible());
    QTest::touchEvent(window, touch).press(0, selection, window);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, selection, window);
    QVERIFY(waitForFramePresentation(window));
    auto *header = item("togglePlaceCoordinates");
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(header, center));
    QVERIFY(CheckedTouch::tapControl(window, touch, header));
    QTRY_VERIFY(panel->property("coordinatesExpanded").toBool());
    QVERIFY(waitForFramePresentation(window));
    auto *details = item("placeDetailsScroll");
    auto *link = item("copyPlaceCoordinatesMapLink");
    QVERIFY(details && link);
    QTRY_VERIFY(details->property("contentHeight").toReal() > details->height());
    QVERIFY(!CheckedTouch::centerVisibleThroughClips(link, center));
    const auto before = map->center();
    const auto swipeUp = [window, touch](QPoint start, int distance) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, start - QPoint(0, distance * step / 10), window);
        }
        QTest::touchEvent(window, touch).release(0, start - QPoint(0, distance), window);
    };
    QVERIFY(CheckedTouch::centerVisibleThroughClips(header, center));
    swipeUp(center.toPoint(), 100);
    QTRY_VERIFY(details->property("contentY").toReal() > 0);
    QTRY_VERIFY(!details->property("moving").toBool());
    QCOMPARE(map->center(), before);
    for (int i = 0; i < 8 && !details->property("atYEnd").toBool(); ++i) {
        swipeUp(details->mapToScene({details->width() * 0.6, details->height() - 24}).toPoint(),
                qRound(details->height() * 0.75));
        QTRY_VERIFY(!details->property("moving").toBool());
        QCOMPARE(map->center(), before);
    }
    QVERIFY(details->property("atYEnd").toBool());
    QVERIFY(CheckedTouch::centerVisibleThroughClips(link, center));
    QGuiApplication::clipboard()->clear();
    QVERIFY(CheckedTouch::tapControl(window, touch, link));
    QTRY_VERIFY(QGuiApplication::clipboard()->text().startsWith(QStringLiteral("https://osmand.net/map?pin=")));
    QCOMPARE(map->center(), before);

    const QPoint exposedMap(180, 200);
    QVERIFY(!panel->contains(panel->mapFromScene(exposedMap)));
    swipeUp(exposedMap, 80);
    QTRY_VERIFY(map->center() != before);
    QVERIFY(panel->isVisible());

    // A drag that starts on the map must release cleanly even if it ends on
    // the panel; a subsequent exposed-map drag must still work.
    const auto panelTop = panel->mapToScene({0, 0}).y();
    const QPoint edgeStart(180, qRound(panelTop) - 25);
    const QPoint edgeEnd(180, qRound(panelTop) + 60);
    QVERIFY(!panel->contains(panel->mapFromScene(edgeStart)));
    QVERIFY(panel->contains(panel->mapFromScene(edgeEnd)));
    const auto beforeEdge = map->center();
    QTest::touchEvent(window, touch).press(0, edgeStart, window);
    for (int step = 1; step <= 10; ++step) {
        QTest::qWait(25);
        QTest::touchEvent(window, touch).move(0, edgeStart + (edgeEnd - edgeStart) * step / 10, window);
    }
    QTest::touchEvent(window, touch).release(0, edgeEnd, window);
    QTRY_VERIFY(map->center() != beforeEdge);
    const auto afterEdge = map->center();
    swipeUp(exposedMap, 80);
    QTRY_VERIFY(map->center() != afterEdge);
}

void MapMarkerTest::scrollsEmptyMarkerInstructionsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 640}, {QStringLiteral("height"), 280},
                                          {QStringLiteral("markers"), QVariant::fromValue(&markers)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *list = sceneItem(window->contentItem(), QStringLiteral("mapMarkersList"));
    auto *instructions = sceneItem(window->contentItem(), QStringLiteral("markersEmptyInstructions"));
    QVERIFY(list && instructions);
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    const auto initialY = list->property("contentY").toReal();
    auto *touch = QTest::createTouchDevice();
    const auto start = list->mapToScene({list->width() * 0.5, list->height() - 15}).toPoint();
    const auto end = list->mapToScene({list->width() * 0.5, 15}).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 10; ++step) {
        QTest::qWait(25);
        QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 10, window);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(list->property("contentY").toReal() > initialY);
    QTRY_VERIFY(!list->property("moving").toBool());
    const auto top = instructions->mapToItem(list, {0, 0}).y();
    const auto bottom = instructions->mapToItem(list, {0, instructions->height()}).y();
    QVERIFY(top >= 0);
    QVERIFY(bottom <= list->height());
    saveScreenshot(window, QStringLiteral("short-map-markers-instructions.png"));

    QVERIFY(markers.add(QStringLiteral("Marker"), {24, 56}));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry")));
    QTRY_VERIFY(!instructions->isVisible());
    QTRY_VERIFY(list->property("contentY").toReal() <= 0);
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(
        sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry")), center));

    markers.remove(0);
    window->resize(390, 720);
    QTRY_VERIFY(instructions->isVisible());
    QTRY_VERIFY(instructions->mapToItem(list, {0, 0}).y() >= 0);
    QTRY_VERIFY(instructions->mapToItem(list, {0, instructions->height()}).y() <= list->height());
}

void MapMarkerTest::managesMapMarkersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("markers"), QVariant::fromValue(&markers)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = testMap();
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    const MarkerFrames frames{window};
    QVERIFY(frames.hasCleanBaseline());

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [window, touch, &item](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    const auto openMarkers = [window] {
        auto *action = window->findChild<QObject *>(QStringLiteral("markersAction"));
        if (!action || !QMetaObject::invokeMethod(action, "trigger"))
            return false;
        waitForLayers(window);
        return !QTest::currentTestFailed();
    };
    QVERIFY(openMarkers());
    const auto emptyState = [window] { return sceneItem(window->contentItem(), QStringLiteral("markersEmptyState")); };
    QTRY_VERIFY(emptyState() && emptyState()->isVisible());
    QTRY_VERIFY(item("markersEmptyImage") && item("markersEmptyImage")->property("status").toInt() == 1);
    saveScreenshot(window, QStringLiteral("phone-map-markers-empty.png"));
    auto *markersPage = sceneItem(window->contentItem(), QStringLiteral("markersPage"));
    QVERIFY(markersPage && QMetaObject::invokeMethod(markersPage, "closeRequested"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    const auto position = sceneCenter(map) + QPoint(40, 35);
    const auto cameraCenter = map->center();
    const auto cameraZoom = map->zoom();
    const auto cameraAzimuth = map->azimuth();
    const auto cameraElevation = map->elevation();
    const auto cameraStable = [map, cameraCenter, cameraZoom, cameraAzimuth, cameraElevation] {
        return QLineF(map->center(), cameraCenter).length() < 0.000001
            && qAbs(map->zoom() - cameraZoom) < 0.001
            && qAbs(map->azimuth() - cameraAzimuth) < 0.001
            && qAbs(map->elevation() - cameraElevation) < 0.001;
    };
    const auto panel = [window] { return sceneItem(window->contentItem(), QStringLiteral("placePanel")); };
    QVERIFY(panel());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(panel() && panel()->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    QVERIFY(panel());
    const auto selected = panel()->property("location").toPointF();
    QVERIFY(tap("markPlace"));
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().constFirst().location, selected);
    QTRY_VERIFY(panel() && !panel()->isVisible());
    QVERIFY(frames.showsPin(position, cameraStable));
    QVERIFY(cameraStable());
    saveScreenshot(window, QStringLiteral("phone-map-markers-pin.png"));

    QVERIFY(openMarkers());
    QTRY_VERIFY(item("mapMarkerEntry"));
    const auto markerName = item("mapMarkerEntry")->property("text").toString();
    QVERIFY(!markerName.isEmpty());
    const auto accessibleMarkerName = markerName + QStringLiteral(" (1)");
    const auto flag = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapMarkerFlag")); };
    QTRY_VERIFY(flag() && flag()->isVisible() && flag()->property("valid").toBool());
    QTRY_VERIFY(flag() && flag()->width() > 0 && flag()->height() > 0);
    QCOMPARE(flag()->property("color").value<QColor>(), MapMarkers::color(0));
    const auto passButton = [window] { return sceneItem(window->contentItem(), QStringLiteral("toggleMarkerPassed")); };
    const auto passCircle = [window] { return sceneItem(window->contentItem(), QStringLiteral("markerPassedCircle")); };
    const auto passIcon = [window] { return sceneItem(window->contentItem(), QStringLiteral("markerPassedIcon")); };
    const auto passReady = [&] {
        return passButton() && passCircle() && passCircle()->isVisible()
            && passIcon() && passIcon()->property("valid").toBool();
    };
    QTRY_VERIFY(passReady());
    QCOMPARE(passCircle()->width(), passCircle()->height());
    QVERIFY(passCircle()->width() < passButton()->width());
    auto *accessiblePass = QAccessible::queryAccessibleInterface(passButton());
    QVERIFY(accessiblePass);
    QCOMPARE(accessiblePass->role(), QAccessible::Button);
    QCOMPARE(accessiblePass->text(QAccessible::Name), QStringLiteral("Mark %1 as passed").arg(accessibleMarkerName));
    auto *actions = sceneItem(window->contentItem(), QStringLiteral("markerActions"));
    auto *accessibleActions = actions ? QAccessible::queryAccessibleInterface(actions) : nullptr;
    QVERIFY(accessibleActions);
    QCOMPARE(accessibleActions->role(), QAccessible::Button);
    QCOMPARE(accessibleActions->text(QAccessible::Name), QStringLiteral("Actions for marker %1").arg(accessibleMarkerName));
    QVERIFY(emptyState() && !emptyState()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-map-markers.png"));
    const auto tapCircleMargin = [window, touch](QQuickItem *button) {
        if (!button || !button->isVisible())
            return false;
        const auto point = button->mapToScene(QPointF(button->width() * 0.1, button->height() * 0.5)).toPoint();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    QVERIFY(tapCircleMargin(passButton()));
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    QTRY_VERIFY(flag() && flag()->isVisible() && flag()->property("valid").toBool()
                && flag()->property("color").value<QColor>() != MapMarkers::color(0));
    QTRY_VERIFY(passReady());
    accessiblePass = QAccessible::queryAccessibleInterface(passButton());
    QVERIFY(accessiblePass);
    QCOMPARE(accessiblePass->text(QAccessible::Name), QStringLiteral("Restore marker %1").arg(accessibleMarkerName));
    saveScreenshot(window, QStringLiteral("phone-map-markers-history.png"));
    QVERIFY(tapCircleMargin(passButton()));
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QTRY_VERIFY(flag() && flag()->property("color").value<QColor>() == MapMarkers::color(0));
    QPointer<QObject> selectedMarkersPage(window->findChild<QObject *>(QStringLiteral("markersPage")));
    QVERIFY(selectedMarkersPage);
    bool markerTransitionCompletedBeforePageDestruction = false;
    connect(selectedMarkersPage, &QObject::destroyed, window, [&] {
        markerTransitionCompletedBeforePageDestruction =
            QLineF(map->center(), selected).length() < 0.00001
            && panel() && panel()->isVisible();
    });
    QVERIFY(tap("mapMarkerEntry"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(selectedMarkersPage.isNull());
    QVERIFY(markerTransitionCompletedBeforePageDestruction);
    QTRY_VERIFY(QLineF(map->center(), selected).length() < 0.00001);
    QTRY_VERIFY(panel() && panel()->isVisible());
    const auto selectedId = markers.activeMarkers().constFirst().id;
    QCOMPARE(panel()->property("markerIdentity").toString(), selectedId);
    QCOMPARE(panel()->property("markerState").toInt(), 0);
    auto *placeMarker = item("markPlace");
    QVERIFY(placeMarker);
    QCOMPARE(placeMarker->property("text").toString(), QStringLiteral("Passed"));
    auto *accessiblePlaceMarker = QAccessible::queryAccessibleInterface(placeMarker);
    QVERIFY(accessiblePlaceMarker);
    QCOMPARE(accessiblePlaceMarker->text(QAccessible::Name), QStringLiteral("Mark as passed"));
    QVERIFY(tap("markPlace"));
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    QCOMPARE(markers.rowCount(), 1);
    QCOMPARE(markers.markerState(selectedId), 1);
    QVERIFY(openMarkers());
    QTRY_VERIFY(item("mapMarkerEntry"));
    QVERIFY(tap("mapMarkerEntry"));
    waitForLayers(window);
    QTRY_VERIFY(panel() && panel()->isVisible());
    QCOMPARE(panel()->property("markerState").toInt(), 1);
    placeMarker = item("markPlace");
    QVERIFY(placeMarker);
    QCOMPARE(placeMarker->property("text").toString(), QStringLiteral("Restore"));
    accessiblePlaceMarker = QAccessible::queryAccessibleInterface(placeMarker);
    QVERIFY(accessiblePlaceMarker);
    QCOMPARE(accessiblePlaceMarker->text(QAccessible::Name), QStringLiteral("Restore marker"));
    QVERIFY(tap("markPlace"));
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().constFirst().id, selectedId);
    QCOMPARE(markers.rowCount(), 1);
    QVERIFY(markers.add(QStringLiteral("Same position"), selected));
    QCOMPARE(markers.rowCount(), 2);
    for (int i = 0; i < 24; ++i)
        QVERIFY(markers.add(QStringLiteral("Marker %1").arg(i), {24.0 + i * 0.001, 56.9}));
    QVERIFY(openMarkers());
    auto *list = sceneItem(window->contentItem(), QStringLiteral("mapMarkersList"));
    QVERIFY(list && list->height() > 0);
    QTRY_VERIFY(!list->property("atYEnd").toBool() && !list->property("moving").toBool());
    const QPoint start = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.8)).toPoint();
    const QPoint end = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.3)).toPoint();
    for (int swipe = 0; swipe < 8 && !list->property("atYEnd").toBool(); ++swipe) {
        const auto previousY = list->property("contentY").toDouble();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int i = 1; i <= 10; ++i) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * i / 10, window);
            QTest::qWait(25);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(list->property("contentY").toDouble() > previousY && !list->property("moving").toBool());
    }
    QTRY_VERIFY(list->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-markers-scrolled.png"));
}
