#include <OsmAndCore/QtExtensions.h>

#include "OfflineMapsTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QImage>
#include <QElapsedTimer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

static int greenScore(QRgb pixel)
{
    return 2 * qGreen(pixel) - qRed(pixel) - qBlue(pixel);
}

// The mask is derived once from the untinted reference and the initial enabled
// frame. Compare each sample, not just the overall amount of green: leaving one
// part of the installed region behind must not look like successful removal.
static bool matchesRegion(const QImage &reference, const QImage &enabled,
                          const QImage &actual, bool expectTint)
{
    if (reference.isNull() || enabled.size() != reference.size()
        || actual.size() != reference.size())
        return false;

    int coverage[4] = {};
    int quadrantMismatches[4] = {};
    int masked = 0;
    int mismatched = 0;
    // The central half of the crop is the interior around Paris, away from
    // unrelated controls and the region boundary.
    for (int y = reference.height() / 4; y < reference.height() * 3 / 4; y += 2) {
        for (int x = reference.width() / 4; x < reference.width() * 3 / 4; x += 2) {
            const int base = greenScore(reference.pixel(x, y));
            const int tint = greenScore(enabled.pixel(x, y)) - base;
            const auto colored = enabled.pixel(x, y);
            if (tint < 12 || qGreen(colored) <= qRed(colored)
                || qGreen(colored) <= qBlue(colored))
                continue;
            ++masked;
            const int quadrant = 2 * (y >= reference.height() / 2)
                + (x >= reference.width() / 2);
            ++coverage[quadrant];
            const int observed = greenScore(actual.pixel(x, y)) - base;
            const auto actualPixel = actual.pixel(x, y);
            const auto basePixel = reference.pixel(x, y);
            const bool baseColor = qAbs(qRed(actualPixel) - qRed(basePixel)) <= 4
                && qAbs(qGreen(actualPixel) - qGreen(basePixel)) <= 4
                && qAbs(qBlue(actualPixel) - qBlue(basePixel)) <= 4;
            if (expectTint ? observed < tint * 3 / 4 : !baseColor) {
                ++mismatched;
                ++quadrantMismatches[quadrant];
            }
        }
    }
    const int samples = ((reference.width() / 2 + 1) / 2) * ((reference.height() / 2 + 1) / 2);
    // Paris lies inside the fixture. A tint confined to one side must not
    // become the reference for later hides and restores.
    for (const int count : coverage) {
        if (count < samples / 20)
            return false;
    }
    for (int quadrant = 0; quadrant < 4; ++quadrant) {
        if (quadrantMismatches[quadrant] * 100 > coverage[quadrant] * 2)
            return false;
    }
    return masked >= samples / 5 && mismatched * 100 <= masked * 2;
}

void OfflineMapsTest::togglesDownloadedMapBoundariesWithTouch()
{
    if (qEnvironmentVariableIsEmpty("OSMLIN_REGIONS_FILE"))
        QSKIP("Set OSMLIN_REGIONS_FILE to the upstream regions.ocbf fixture");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(
        directory.filePath(QStringLiteral("France_ile-de-france_europe.obf")), "fixture"));
    MapDownloads downloads(directory.path());
    QVERIFY(!downloads.downloadedRegions().isEmpty());

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {2.35, 48.86}, 7);
    QTRY_VERIFY(map->mapAvailable() && !map->mapsLoading());
    QTRY_COMPARE(map->zoom(), 7.0f);
    QTRY_VERIFY(qAbs(map->center().x() - 2.35) < 0.01);
    QTRY_VERIFY(qAbs(map->center().y() - 48.86) < 0.01);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;

    // The Paris fixture may render a uniform base. Wait for a non-null,
    // unchanged frame before attaching the provider, not for map detail.
    QImage reference;
    QElapsedTimer stable;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto image = mapImage(window);
        if (image.isNull()) {
            reference = {};
            stable.invalidate();
            return false;
        }
        if (image != reference) {
            reference = image;
            stable.restart();
            return false;
        }
        return stable.isValid() && stable.elapsed() >= 500;
    })(), 15000);
    map->setMapDownloads(&downloads);
    QVERIFY(map->downloadedRegionsAvailable());
    QVERIFY(map->showDownloadedRegions());
    QImage withBoundaries;
    // Sample after distinct swaps. grabWindow can render a later frame, so
    // this checks sustained appearance, not the identity of a presented buffer.
    const auto waitForRegionFrames = [&](bool expectTint) {
        QSignalSpy swaps(window, &QQuickWindow::frameSwapped);
        if (!swaps.isValid())
            return false;
        QElapsedTimer timer;
        timer.start();
        int matchingFrames = 0;
        const bool initializing = withBoundaries.isNull();
        while (timer.elapsed() < 15000) {
            window->update();
            if (!swaps.wait(1000))
                continue;
            const auto frame = mapImage(window);
            if (initializing && !matchingFrames)
                withBoundaries = frame;
            if (!matchesRegion(reference, withBoundaries, frame, expectTint))
                matchingFrames = 0;
            else if (++matchingFrames == 3)
                return true;
        }
        return false;
    };
    QVERIFY(waitForRegionFrames(true));
    map->setShowDownloadedRegions(false);
    QVERIFY(waitForRegionFrames(false));
    map->setShowDownloadedRegions(true);
    QVERIFY(waitForRegionFrames(true));
    saveScreenshot(window, QStringLiteral("phone-downloaded-map-boundaries.png"));

    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure);
    auto *touch = QTest::createTouchDevice();
    const auto touchToggle = [&](bool enabled) {
        QVERIFY(QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        const auto page = [&] {
            return sceneItem(window->contentItem(), QStringLiteral("configureMapPage"));
        };
        QTRY_VERIFY(page() && page()->isVisible());
        const auto list = [&] {
            auto *current = page();
            return current ? sceneItem(current, QStringLiteral("mapConfigurationList")) : nullptr;
        };
        QTRY_VERIFY(list());
        const auto entries = list()->property("model").toList();
        int index = 0;
        while (index < entries.size()
            && !entries.at(index).toMap().value(QStringLiteral("downloadedRegions")).toBool())
            ++index;
        QVERIFY(index < entries.size());
        QVERIFY(QMetaObject::invokeMethod(list(), "positionViewAtIndex",
            Q_ARG(int, index), Q_ARG(int, 2))); // ListView.Center
        const auto toggle = [&] {
            auto *current = list();
            return current ? sceneItem(current, QStringLiteral("showDownloadedRegions")) : nullptr;
        };
        QTRY_VERIFY(toggle() && toggle()->isVisible() && toggle()->isEnabled());
        QTRY_VERIFY(toggle() && toggle()->width() > 0 && toggle()->height() > 0);
        QCOMPARE(toggle()->property("checked").toBool(), !enabled);
        QTRY_VERIFY(list() && toggle() && list()->mapRectToScene(list()->boundingRect()).contains(
            toggle()->mapRectToScene(toggle()->boundingRect())));
        QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(
            toggle()->mapRectToScene(toggle()->boundingRect())));
        const auto position = sceneCenter(toggle());
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_COMPARE(map->showDownloadedRegions(), enabled);
        QTRY_VERIFY(toggle() && toggle()->property("checked").toBool() == enabled);
        QVERIFY(page());
        auto *close = page()->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(!page() || !page()->isVisible());
    };
    touchToggle(false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(waitForRegionFrames(false));
    touchToggle(true);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(waitForRegionFrames(true));
}
