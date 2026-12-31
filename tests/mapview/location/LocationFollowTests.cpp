#include <OsmAndCore/QtExtensions.h>

#include "LocationTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "map/LocationRadius.h"
#include "map/location/RouteConePolicy.h"
#include "fixtures/MapDownloadFixtures.h"
#include "settings/ApplicationProfiles.h"
#include "search/CoordinateFormats.h"
#include "map/MapSession.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>
#include <optional>

using namespace MapViewTestSupport;
using CheckedTouch::tapControl;

void LocationTest::routeConeVisibilityTransitions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapView map;
    auto *planner = map.routePlanner();
    const auto visible = [&](bool compassUp) {
        return LocationRadius::viewAngleVisible(
            LocationRadius::Both, false, false, true,
            RouteConePolicy::suppressCompassUp(compassUp, true, planner->state(), planner->guiding()), 90);
    };
    QVERIFY(!visible(true));
    QVERIFY(visible(false));
    planner->begin();
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QVERIFY(visible(true));
    planner->choosePoint(QPointF(24.15, 56.92632));
    QCOMPARE(planner->state(), RoutePlanner::PickDestination);
    QVERIFY(visible(true));
    planner->clear();
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!visible(true));
    QVERIFY(visible(false));

    const auto path = directory.filePath(QStringLiteral("route.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(path, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="56.92632" lon="24.15"/><trkpt lat="56.92632" lon="24.17"/></trkseg></trk></gpx>)")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
    QVERIFY(planner->followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(visible(true));
    planner->startGuidance();
    QTRY_VERIFY(planner->guiding());
    QVERIFY(!visible(true));
    QVERIFY(visible(false));
    planner->pauseGuidance();
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(!planner->guiding());
    QVERIFY(visible(true));
    planner->startGuidance();
    QTRY_VERIFY(planner->guiding());
    QVERIFY(!visible(true));
    planner->clear();
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!visible(true));
    QVERIFY(visible(false));
}

enum class AccuracyRegion { OutsideMarker, Ring };

static std::optional<int> accuracyPixelDifference(const QImage &reference, const QImage &frame,
                                                  AccuracyRegion region = AccuracyRegion::OutsideMarker)
{
    if (reference.isNull() || frame.isNull() || frame.size() != reference.size())
        return std::nullopt;
    const auto image = frame.convertToFormat(QImage::Format_RGB32);
    int changed = 0;
    const QPoint center(image.width() / 2, image.height() / 2);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const int dx = x - center.x(), dy = y - center.y();
            if (region == AccuracyRegion::Ring) {
                const int distanceSquared = dx * dx + dy * dy;
                if (distanceSquared < 25 * 25 || distanceSquared > 75 * 75)
                    continue;
            } else if (qAbs(dx) < 25 && qAbs(dy) < 25) {
                continue;
            }
            const auto a = image.pixel(x, y);
            const auto b = reference.pixel(x, y);
            if (qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b))
                    + qAbs(qBlue(a) - qBlue(b)) > 30)
                ++changed;
        }
    return changed;
}

void LocationTest::followsLocationWithTouch()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->routePlanner()->setAutoZoomScale(RoutePlanner::ZoomOff);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    map->restoreMaps({fixture}, first, 13);
    QTRY_COMPARE(map->zoom(), 13);

    auto *button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QVERIFY(button);
    auto *indicator = sceneItem(button, QStringLiteral("locationFollowingIndicator"));
    QVERIFY(indicator && !indicator->isVisible());
    const auto buttonPoint = sceneCenter(button);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, buttonPoint, window);
    QTest::touchEvent(window, touch).release(0, buttonPoint, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(indicator->isVisible());
    QVERIFY(!location.message().isEmpty());
    QCOMPARE(source->starts, 1);

    const QPointF second(24.1612, 56.92632);
    source->report(first, 1);
    source->report(second, 2);
    QTRY_VERIFY(QLineF(map->center(), second).length() < 0.00001);
    QCOMPARE(map->zoom(), 15);
    QVERIFY(location.message().isEmpty());
    const auto size = map->size() / 2;
    map->zoomAt(QPointF(size.width(), size.height()), 1);
    QTRY_COMPARE(map->zoom(), 16);
    QVERIFY(location.following());
    QTRY_VERIFY(showsRoute(mapImage(window))); // Same blue as the route stroke, no route active.
    saveScreenshot(window, QStringLiteral("phone-location.png"));

    // Keep an on-route fix and the viewport fixed while projection is toggled.
    // The marker itself stays put; the pixels outside it are the accuracy circle.
    QTemporaryDir routeDirectory;
    QVERIFY(routeDirectory.isValid());
    const auto routePath = routeDirectory.filePath(QStringLiteral("circle.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(routePath, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="56.92632" lon="24.15"/><trkpt lat="56.92632" lon="24.17"/></trkseg></trk></gpx>)")));
    Tracks routeTracks(routeDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(routeTracks.importGpx(QUrl::fromLocalFile(routePath)));
    auto *planner = map->routePlanner();
    planner->setProfile(QStringLiteral("car"));
    QVERIFY(planner->followTrack(&routeTracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    source->report(second, 3, 0, -1, 0);
    QTRY_COMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 0.0);
    QTest::qWait(1000);
    const QImage restingWithoutRadius = mapImage(window).convertToFormat(QImage::Format_RGB32);
    QVERIFY(!restingWithoutRadius.isNull());
    source->report(second, 4, 40, -1, 0);
    QTRY_COMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 40.0);
    const auto hasMoreThan = [](const std::optional<int> &count, int threshold) {
        return count && *count > threshold;
    };
    const auto hasFewerThan = [](const std::optional<int> &count, int threshold) {
        return count && *count < threshold;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(accuracyPixelDifference(restingWithoutRadius, mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-resting.png"));
    map->setLocationRadiusVisibility(0);
    QImage radiusOff;
    const auto captureRadiusOffFrame = [&] {
        radiusOff = mapImage(window).convertToFormat(QImage::Format_RGB32);
        return hasFewerThan(accuracyPixelDifference(restingWithoutRadius, radiusOff), 100);
    };
    QTRY_VERIFY_WITH_TIMEOUT(captureRadiusOffFrame(), 10000);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-off.png"));
    const auto ringDifference = [&radiusOff](const QImage &frame) {
        return accuracyPixelDifference(radiusOff, frame, AccuracyRegion::Ring);
    };
    QTest::qWait(500);
    QVERIFY(hasFewerThan(ringDifference(mapImage(window)), 100));
    map->setLocationRadiusVisibility(3);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(accuracyPixelDifference(restingWithoutRadius, mapImage(window)), 100), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(ringDifference(mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-on.png"));
    map->setLocationRadiusVisibility(0);
    QTRY_VERIFY_WITH_TIMEOUT(hasFewerThan(ringDifference(mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-off-again.png"));
    map->setLocationRadiusVisibility(3);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(ringDifference(mapImage(window)), 100), 10000);
    planner->startGuidance();
    bool snapped = false;
    QTRY_VERIFY((planner->displayPosition(location.fix(), &snapped), snapped));
    QTest::qWait(1000);
    const QImage withoutRadius = mapImage(window).convertToFormat(QImage::Format_RGB32);
    QVERIFY(!withoutRadius.isNull());
    saveScreenshot(window, QStringLiteral("phone-location-circle-snapped.png"));
    const auto changedPixels = [&withoutRadius](const QImage &frame) {
        return accuracyPixelDifference(withoutRadius, frame);
    };
    planner->setSnapToRoad(false);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(changedPixels(mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-unsnapped.png"));
    planner->setSnapToRoad(true);
    QTRY_VERIFY_WITH_TIMEOUT(hasFewerThan(changedPixels(mapImage(window)), 100), 10000);
    planner->setSnapToRoad(false);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(changedPixels(mapImage(window)), 100), 10000);
    location.prepareForSleep(true);
    QTRY_VERIFY_WITH_TIMEOUT(hasFewerThan(changedPixels(mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-lost.png"));
    location.prepareForSleep(false);
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report(second, 5, 40, -1, 0);
    QTRY_VERIFY_WITH_TIMEOUT(hasMoreThan(changedPixels(mapImage(window)), 100), 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-restored.png"));
    planner->stopGuidance();

    const auto center = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).move(0, center + QPoint(40, 35), window);
    QTRY_VERIFY(!location.following());
    QTRY_VERIFY(!indicator->isVisible());
    QTest::touchEvent(window, touch).move(0, center + QPoint(80, 65), window);
    QTRY_VERIFY(QLineF(map->center(), second).length() > 0.0001);
    QTest::touchEvent(window, touch).release(0, center + QPoint(80, 65), window);
    QTest::qWait(100);
    const auto panned = map->center();
    source->report(first, 6);
    source->report(second, 2); // Ignore an out-of-order update.
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(first.y(), first.x(), 35));
    QCOMPARE(map->center(), panned);

    const auto currentButtonPoint = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, currentButtonPoint, window);
    QTest::touchEvent(window, touch).release(0, currentButtonPoint, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(QLineF(map->center(), first).length() < 0.00001);
    QCOMPARE(map->zoom(), 16);
    QCOMPARE(source->starts, 2);
    location.prepareForSleep(true);
    QCOMPARE(source->stops, 2);
    QVERIFY(location.following());
    QVERIFY(!location.fix().isValid());
    source->report(second, 7);
    QVERIFY(!location.fix().isValid());
    location.prepareForSleep(false);
    QCOMPARE(source->starts, 3);
    source->report(first, 6);
    QVERIFY(!location.fix().isValid());
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report(second, 8);
    QTRY_VERIFY(QLineF(map->center(), second).length() < 0.00001);
    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QVERIFY(!location.following());
    QCOMPARE(location.message(), QStringLiteral("Location access is unavailable. Check location permissions and services."));
}

void LocationTest::filtersSpeedsForAutoZoom()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(0, NavigationZoom::far, {}));
    QVERIFY(!zoom.lookAhead(20, NavigationZoom::far, {}));
    QCOMPARE(zoom.lookAhead(22, NavigationZoom::far, {}), std::optional(20 * 45 / 1.4));
    QVERIFY(!zoom.lookAhead(21, NavigationZoom::far, {})); // Noise reverses the trend.
    QVERIFY(!zoom.lookAhead(qQNaN(), NavigationZoom::far, {}));
    QCOMPARE(zoom.lookAhead(20, NavigationZoom::close, {{1, 25}}), std::optional(50.0));
    QCOMPARE(zoom.lookAhead(19, NavigationZoom::farthest, {{1, 900}}), std::optional(900.0));
    QCOMPARE(zoom.lookAhead(18, NavigationZoom::farthest, {{2, 1000}}), std::optional(19 * 45.0));
    zoom.reset();
    QVERIFY(!zoom.lookAhead(10, NavigationZoom::far, {}));
}

namespace {
void chooseCalculationMethod(QQuickWindow *window, QPointingDevice *touch, RoutePlanner *planner)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("temporaryLimitationsOption") && item("temporaryLimitationsOption")->isVisible());
    QVERIFY(item("temporaryLimitationsOption")->property("checked").toBool());
    QVERIFY(tapControl(window, touch, item("temporaryLimitationsOption")));
    QTRY_VERIFY(!planner->considerTemporaryLimitations());
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    saveScreenshot(window, QStringLiteral("phone-route-conditional-limits.png"));
    auto *mobileMethod = item("routeCalculationMethodMobile");
    QVERIFY(mobileMethod);
    if (mobileMethod->isVisible()) {
        QVERIFY(tapControl(window, touch, mobileMethod));
        auto *methodSheet = window->findChild<QObject *>(QStringLiteral("routeCalculationMethodSheet"));
        QVERIFY(methodSheet);
        QTRY_VERIFY(methodSheet->property("opened").toBool());
        auto *methods = qvariant_cast<QQuickItem *>(methodSheet->property("contentItem"));
        QVERIFY(methods);
        for (int i = 0; i < 3; ++i) {
            const auto name = QStringLiteral("routeCalculationSheetChoice-%1").arg(i);
            QTRY_VERIFY(sceneItem(methods, name));
            const auto description = QStringLiteral("routeCalculationSheetDescription-%1").arg(i);
            QVERIFY(sceneItem(methods, description));
            QVERIFY(!sceneItem(methods, description)->property("text").toString().isEmpty());
        }
        auto *standard = sceneItem(methods, QStringLiteral("routeCalculationSheetChoice-1"));
        QVERIFY(sceneItem(methods, QStringLiteral("routeCalculationSheetDescription-1"))
                    ->property("text").toString().contains(QStringLiteral("different dates")));
        saveScreenshot(window, QStringLiteral("phone-route-method-sheet.png"));
        QVERIFY(tapControl(window, touch, standard));
        QTRY_VERIFY(!methodSheet->property("opened").toBool());
        QTRY_COMPARE(planner->calculationMethod(), RoutePlanner::StandardOnly);
        QVERIFY(tapControl(window, touch, mobileMethod));
        QTRY_VERIFY(methodSheet->property("opened").toBool());
        standard = sceneItem(methods, QStringLiteral("routeCalculationSheetChoice-1"));
        QVERIFY(standard && standard->property("checked").toBool());
        QVERIFY(tapControl(window, touch, standard));
        QTRY_VERIFY(!methodSheet->property("opened").toBool());
    } else {
        QTRY_VERIFY(item("routeCalculationMethod") && item("routeCalculationMethod")->isVisible());
        QVERIFY(tapControl(window, touch, item("routeCalculationMethod")));
        auto *methodPopup = qvariant_cast<QObject *>(item("routeCalculationMethod")->property("popup"));
        QVERIFY(methodPopup);
        QTRY_VERIFY(methodPopup->property("opened").toBool());
        auto *methods = qvariant_cast<QQuickItem *>(methodPopup->property("contentItem"));
        QTRY_VERIFY(sceneItem(methods, QStringLiteral("routeCalculationMethod-1")));
        QVERIFY(tapControl(window, touch, sceneItem(methods, QStringLiteral("routeCalculationMethod-1"))));
    }
    QTRY_COMPARE(planner->calculationMethod(), RoutePlanner::StandardOnly);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    saveScreenshot(window, QStringLiteral("phone-route-method-settings.png"));
}

template<typename Center>
void chooseVoiceOptions(QQuickWindow *window, QPointingDevice *touch, RoutePlanner *planner,
                        const Center &centerInOptions)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    planner->setAvailableVoiceEngines({QStringLiteral("test-engine")});
    auto *voice = item("voiceProvider");
    QVERIFY(centerInOptions(voice));
    QVERIFY(tapControl(window, touch, voice));
    auto *voicePopup = qvariant_cast<QObject *>(voice->property("popup"));
    QVERIFY(voicePopup);
    QTRY_VERIFY(voicePopup->property("opened").toBool());
    auto *voiceChoices = qvariant_cast<QQuickItem *>(voicePopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(voiceChoices, QStringLiteral("voiceProvider-1")));
    QVERIFY(tapControl(window, touch, sceneItem(voiceChoices, QStringLiteral("voiceProvider-1"))));
    QTRY_COMPARE(planner->voiceProvider(), QStringLiteral("disabled"));
    QVERIFY(!planner->voiceMuted());
    saveScreenshot(window, QStringLiteral("phone-voice-provider.png"));
    QVERIFY(tapControl(window, touch, voice));
    QTRY_VERIFY(voicePopup->property("opened").toBool());
    QTRY_VERIFY(sceneItem(voiceChoices, QStringLiteral("voiceProvider-2")));
    QVERIFY(tapControl(window, touch, sceneItem(voiceChoices, QStringLiteral("voiceProvider-2"))));
    QTRY_COMPARE(planner->voiceProvider(), QStringLiteral("test-engine"));
    auto *streets = item("speakStreetNamesOption");
    QVERIFY(centerInOptions(streets));
    QVERIFY(streets->property("checked").toBool());
    QVERIFY(tapControl(window, touch, streets));
    QTRY_VERIFY(!planner->speakStreetNames());
    saveScreenshot(window, QStringLiteral("phone-speak-street-names.png"));
}
}

void LocationTest::autoZoomsWhileFollowing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFar);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    map->restoreMaps({fixture}, first, 13);
    QTRY_COMPARE(map->zoom(), 13);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("myLocation") && item("myLocation")->isVisible());
    QVERIFY(tapControl(window, touch, item("myLocation")));
    QTRY_VERIFY(location.following());
    source->report(first, 1, 5, 90, 0);
    QTRY_COMPARE(map->zoom(), 15);
    source->report(first, 2, 5, 90, 40);
    source->report(first, 3, 5, 90, 42);
    QTRY_VERIFY_WITH_TIMEOUT(map->zoom() < 14.85, 5000);
    QVERIFY(QLineF(map->center(), first).length() < 0.00001);
    saveScreenshot(window, QStringLiteral("phone-auto-zoom.png"));

    const auto beforeManualZoom = map->zoom();
    map->zoomAt(QPointF(map->width() / 2, map->height() / 2), 1);
    QTRY_VERIFY2(map->zoom() > beforeManualZoom + 0.8,
                 qPrintable(QStringLiteral("Zoom before input: %1; after: %2").arg(beforeManualZoom).arg(map->zoom())));
    const auto manualZoom = map->zoom();
    source->report(first, 4, 5, 90, 45);
    source->report(first, 5, 5, 90, 48);
    QTest::qWait(500);
    QCOMPARE(map->zoom(), manualZoom);
    QVERIFY(location.following());
}

void LocationTest::restoresNavigationOptionsByProfile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFar);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    map->restoreMaps({fixture}, first, 13);
    QTRY_COMPARE(map->zoom(), 13);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    planner->beginFrom(first);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("autoZoomScale") && item("autoZoomScale")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    chooseCalculationMethod(window, touch, planner);
    if (QTest::currentTestFailed())
        return;
    auto *optionsList = item("routeOptionsPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(optionsList && optionsList->height() > 0);
    const auto centerInOptions = [optionsList](QQuickItem *control) {
        if (!control)
            return false;
        const auto center = control->mapToItem(optionsList, QPointF(0, control->height() / 2));
        return optionsList->setProperty(
            "contentY", optionsList->property("contentY").toReal() + center.y() - optionsList->height() / 2);
    };
    auto *zoomChoice = item("autoZoomScale");
    QVERIFY(centerInOptions(zoomChoice));
    QVERIFY(tapControl(window, touch, zoomChoice));
    auto *popup = qvariant_cast<QObject *>(item("autoZoomScale")->property("popup"));
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(popup->property("contentItem"));
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("autoZoomScale-1")));
    QVERIFY(tapControl(window, touch, sceneItem(choices, QStringLiteral("autoZoomScale-1"))));
    QTRY_COMPARE(planner->autoZoomScale(), RoutePlanner::ZoomClose);
    saveScreenshot(window, QStringLiteral("phone-auto-zoom-settings.png"));
    chooseVoiceOptions(window, touch, planner, centerInOptions);
    if (QTest::currentTestFailed())
        return;
    auto *follow = item("autoFollowDelay");
    QVERIFY(centerInOptions(follow));
    QVERIFY(tapControl(window, touch, follow));
    auto *followPopup = qvariant_cast<QObject *>(follow->property("popup"));
    QVERIFY(followPopup);
    QTRY_VERIFY(followPopup->property("opened").toBool());
    auto *followChoices = qvariant_cast<QQuickItem *>(followPopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(followChoices, QStringLiteral("autoFollowDelay-1")));
    QVERIFY(tapControl(window, touch, sceneItem(followChoices, QStringLiteral("autoFollowDelay-1"))));
    QTRY_COMPARE(planner->autoFollowDelay(), 5);
    saveScreenshot(window, QStringLiteral("phone-auto-follow-settings.png"));
    auto *snap = item("snapToRoadOption");
    QVERIFY(centerInOptions(snap));
    QVERIFY(planner->snapToRoad());
    QVERIFY(tapControl(window, touch, snap));
    QTRY_VERIFY(!planner->snapToRoad());
    saveScreenshot(window, QStringLiteral("phone-snap-to-road.png"));
    auto *arrival = item("arrivalDistance");
    QVERIFY(centerInOptions(arrival));
    QVERIFY(tapControl(window, touch, arrival));
    auto *arrivalPopup = qvariant_cast<QObject *>(arrival->property("popup"));
    QVERIFY(arrivalPopup);
    QTRY_VERIFY(arrivalPopup->property("opened").toBool());
    auto *arrivalChoices = qvariant_cast<QQuickItem *>(arrivalPopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(arrivalChoices, QStringLiteral("arrivalDistance-2")));
    QVERIFY(tapControl(window, touch, sceneItem(arrivalChoices, QStringLiteral("arrivalDistance-2"))));
    QTRY_COMPARE(planner->arrivalDistance(), RoutePlanner::ArrivalLate);
    saveScreenshot(window, QStringLiteral("phone-arrival-distance-settings.png"));
    auto *recalc = item("offRouteRecalculation");
    QVERIFY(centerInOptions(recalc));
    QTRY_VERIFY(recalc->isVisible());
    QVERIFY(tapControl(window, touch, recalc));
    QTRY_VERIFY(!planner->offRouteRecalculation());
    auto *reverse = item("wrongDirectionRecalculation");
    QVERIFY(centerInOptions(reverse));
    QTRY_VERIFY(reverse->isVisible());
    QVERIFY(tapControl(window, touch, reverse));
    QTRY_VERIFY(!planner->wrongDirectionRecalculation());
    QVERIFY(tapControl(window, touch, reverse));
    QTRY_VERIFY(planner->wrongDirectionRecalculation());
    QVERIFY(centerInOptions(recalc));
    QVERIFY(tapControl(window, touch, recalc));
    QTRY_VERIFY(planner->offRouteRecalculation());
    auto *distance = item("routeRecalculationDistance");
    QVERIFY(distance);
    QVERIFY(tapControl(window, touch, distance));
    auto *distancePopup = qvariant_cast<QObject *>(distance->property("popup"));
    QVERIFY(distancePopup);
    QTRY_VERIFY(distancePopup->property("opened").toBool());
    auto *distanceChoices = qvariant_cast<QQuickItem *>(distancePopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(distanceChoices, QStringLiteral("routeRecalculationDistance-4")));
    QVERIFY(tapControl(window, touch, sceneItem(distanceChoices, QStringLiteral("routeRecalculationDistance-4"))));
    QTRY_COMPARE(planner->routeRecalculationDistance(), 50.0);
    saveScreenshot(window, QStringLiteral("phone-route-recalculation.png"));
    settings.setValue(QStringLiteral("navigation/autoZoom/bicycle"), QStringLiteral("invalid"));
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.voiceProvider(), QStringLiteral("test-engine"));
    QVERIFY(!restored.voiceMuted());
    QVERIFY(!restored.speakStreetNames());
    QVERIFY(!restored.snapToRoad());
    QCOMPARE(restored.arrivalDistance(), RoutePlanner::ArrivalLate);
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomClose);
    QCOMPARE(restored.autoFollowDelay(), 5);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.voiceProvider(), QStringLiteral("auto"));
    QVERIFY(restored.speakStreetNames());
    QVERIFY(restored.snapToRoad());
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomOff);
    restored.setProfile(QStringLiteral("truck"));
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomFar);
}

void LocationTest::autoFollowRealTimer()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    MapView map;
    map.setLocation(&location);
    auto *planner = map.routePlanner();
    planner->setAutoFollowDelay(5);
    planner->setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    planner->begin();
    planner->choosePoint({24.159547, 56.92607});
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->startGuidance();
    QVERIFY(location.following());
    auto *timer = map.findChild<QTimer *>(QStringLiteral("autoFollowTimer"));
    QVERIFY(timer);
    map.beginGesture({100, 100});
    QVERIFY(!location.following());
    QTest::qWait(3000);
    map.moveGesture({110, 110});
    map.moveGesture({120, 120});
    map.endGesture();
    QTest::qWait(2600);
    QVERIFY(!location.following());
    QTRY_VERIFY_WITH_TIMEOUT(location.following(), 5000);
    QSignalSpy centers(&location, &MapLocation::centerRequested);
    source->report({24.1612, 56.92632}, 1);
    QTRY_VERIFY(!centers.isEmpty());

    map.beginGesture({100, 100});
    map.endGesture();
    QVERIFY(!location.following());
    planner->setAutoFollowDelay(10);
    QCOMPARE(timer->interval(), 10000);
    QTest::qWait(6000);
    QVERIFY(!location.following());
    QTRY_VERIFY_WITH_TIMEOUT(location.following(), 7000);
}

void LocationTest::autoFollowAfterManualMovement()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("follow.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    MapView map;
    map.setLocation(&location);
    auto *planner = map.routePlanner();
    planner->setSettings(settings);
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("pedestrian"));
    QCOMPARE(planner->autoFollowDelay(), 0);
    planner->setProfile(QStringLiteral("truck"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("car"));
    planner->setAutoFollowProfile(QStringLiteral("custom-car"));
    planner->setAutoFollowDelay(5);
    planner->setAutoFollowDelay(7);
    QCOMPARE(planner->autoFollowDelay(), 5);
    planner->setAutoFollowProfile(QStringLiteral("other-car"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setAutoFollowProfile(QStringLiteral("custom-car"));
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setAutoFollowProfile(QStringLiteral("custom-car"));
    QCOMPARE(restored.autoFollowDelay(), 5);

    auto *timer = map.findChild<QTimer *>(QStringLiteral("autoFollowTimer"));
    QVERIFY(timer);
    location.recenter();
    map.beginGesture({100, 100});
    map.endGesture();
    QVERIFY(!timer->isActive()); // Browsing, not navigating.
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    planner->setMaps({fixture});
    planner->begin();
    planner->choosePoint({24.159547, 56.92607});
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->startGuidance();
    QVERIFY(location.following());
    map.beginGesture({100, 100});
    QVERIFY(timer->isActive());
    QCOMPARE(timer->interval(), 5000);
    map.moveGesture({110, 110});
    map.endGesture();
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(location.following());
    map.beginGesture({100, 100});
    map.endGesture();
    planner->stopGuidance();
    QVERIFY(!timer->isActive());
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(!location.following());
}

void LocationTest::autoFollowReentrantLocationChanges()
{
    auto *first = new MapLocation(new TestPositionSource);
    MapLocation replacement(new TestPositionSource);
    MapView map;
    map.setLocation(first);
    auto *planner = map.routePlanner();
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    planner->setMaps({fixture});
    planner->begin();
    planner->choosePoint({24.159547, 56.92607});
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->startGuidance();
    QVERIFY(first->following());
    auto *timer = map.findChild<QTimer *>(QStringLiteral("autoFollowTimer"));
    QVERIFY(timer);

    bool replacementObserved = false;
    connect(&map, &MapView::locationChanged, &map, [&] {
        if (map.location() == &replacement) {
            replacementObserved = true;
            QVERIFY(!timer->isActive());
        }
    });
    connect(first, &MapLocation::followingChanged, &map, [&] {
        if (!first->following())
            map.setLocation(&replacement);
    });
    map.beginGesture({100, 100});
    QVERIFY(replacementObserved);
    QCOMPARE(map.location(), &replacement);
    QVERIFY(timer->isActive()); // The old following state survives replacement.
    map.endGesture();
    delete first;
    QVERIFY(timer->isActive()); // The old location has been disconnected.

    replacement.recenter();
    QVERIFY(!timer->isActive());
    connect(&replacement, &MapLocation::followingChanged, &map, [&] {
        if (!replacement.following())
            planner->stopGuidance();
    });
    map.beginGesture({100, 100});
    QVERIFY(!planner->guiding());
    QVERIFY(!timer->isActive());
    map.endGesture();
}

void LocationTest::autoFollowReentrantLocationDestruction()
{
    auto *location = new MapLocation(new TestPositionSource);
    MapView map;
    map.setLocation(location);
    auto *planner = map.routePlanner();
    planner->setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    planner->begin();
    planner->choosePoint({24.159547, 56.92607});
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->startGuidance();
    QVERIFY(location->following());
    auto *timer = map.findChild<QTimer *>(QStringLiteral("autoFollowTimer"));
    QVERIFY(timer);
    connect(location, &MapLocation::followingChanged, &map, [&] {
        if (!location->following()) {
            delete location;
            location = nullptr;
        }
    });
    map.beginGesture({100, 100});
    QVERIFY(!location);
    QVERIFY(!map.location());
    QVERIFY(timer->isActive());
    map.endGesture();
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(!map.location());
}
