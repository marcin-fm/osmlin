#include "OpenTrackAppearance.h"
#include "tracks/rendering/TrackDisplayCoordinator.h"
#include "tracks/rendering/TrackSlopeDisplay.h"
#include "MapViewTest.h"
#include "mapview/tracks/filter/TrackFilterReentryTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "tracks/Tracks.h"
#include "TrackRenderingWindow.h"

#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <QUrl>
#include <QVariant>

#include <algorithm>
#include <atomic>
#include <memory>

using namespace MapViewTestSupport;

void MapViewTest::trackWallAltitudeColors()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1"><trk>
      <trkseg>
        <trkpt lat="0" lon="0"><ele>0</ele></trkpt>
        <trkpt lat="0" lon="0.001"><ele>17</ele></trkpt>
        <trkpt lat="0" lon="0.002"><ele>25</ele></trkpt>
      </trkseg>
      <trkseg>
        <trkpt lat="1" lon="0"><ele>100</ele></trkpt>
        <trkpt lat="1" lon="0.001"/>
        <trkpt lat="1" lon="0.002"><ele>150</ele></trkpt>
      </trkseg>
      <trkseg>
        <trkpt lat="2" lon="0"><ele>200</ele></trkpt>
        <trkpt lat="2" lon="0.001"><ele>200</ele></trkpt>
      </trkseg>
    </trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walls.gpx"), gpx));

    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("walls.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));

    QVERIFY(tracks.setBatchAppearance({"walls.gpx"}, {
        {"coloring", "elevation"}, {"wallColor", "solid"}}));
    const auto solidSegments = tracks.visibleSegments();
    QCOMPARE(solidSegments.size(), 3);
    QVERIFY(solidSegments.at(0).wallColors.isEmpty());
    QVERIFY(solidSegments.at(1).wallColors.isEmpty());
    QVERIFY(solidSegments.at(2).wallColors.isEmpty());

    QVERIFY(tracks.setBatchAppearance({"walls.gpx"}, {{"wallColor", "altitude"}}));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 3);
    QCOMPARE(segments.at(0).colors,
             (QList<quint32>{0xff5adc5f, 0xff6edf57, 0xff78e053}));
    QCOMPARE(segments.at(1).colors,
             (QList<quint32>{0xffd4ef32, 0xffc8c8c8, 0xffe3933f}));
    QCOMPARE(segments.at(2).colors, (QList<quint32>{0xfff3374d, 0xfff3374d}));
    QCOMPARE(segments.at(0).wallColors,
             (QList<quint32>{0xff2ee62e, 0xffe6a32e, 0xffe62e2e}));
    QCOMPARE(segments.at(1).wallColors,
             (QList<quint32>{0xff2ee62e, 0xffe6e62e, 0xffe62e2e}));
    QCOMPARE(segments.at(2).wallColors, (QList<quint32>{0xffe6e62e, 0xffe6e62e}));
}

void MapViewTest::rendersSlopeGradient()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>11.122</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22.244</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>33.366</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>44.488</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("slope.gpx"), gpx));
    const QByteArray descending = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>44.488</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>33.366</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22.244</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>11.122</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>0</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("descending.gpx"), descending));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("slope.gpx");
    QVERIFY(row >= 0);
    const int descendingRow = tracks.rowForFile("descending.gpx");
    QVERIFY(descendingRow >= 0);
    QVERIFY(tracks.setShown(descendingRow, false));
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(tracks.setGradientAppearance(row, {}, "bold", "slope"));
    QTRY_VERIFY(!tracks.visibleSegments().first().colors.isEmpty());
    const auto color = tracks.visibleSegments().first().colors[2];
    QVERIFY(color != quint32(0xffc8c8c8));
    TrackRenderingWindow rendering;
    rendering.open(tracks, {0, 0});
    if (QTest::currentTestFailed())
        return;
    auto *window = rendering.window;
    QTRY_VERIFY(showsTrack(mapImage(window), color));
    saveScreenshot(window, QStringLiteral("track-slope-rendered.png"));
    QVERIFY(tracks.setShown(tracks.rowForFile("slope.gpx"), false));
    QVERIFY(tracks.setShown(descendingRow, true));
    QVERIFY(tracks.setBatchAppearance({"slope.gpx", "descending.gpx"}, {{"coloring", "slope"}, {"width", "bold"}}));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && !tracks.visibleSegments().first().colors.isEmpty());
    const auto descendingColor = tracks.visibleSegments().first().colors[2];
    QVERIFY(descendingColor != color);
    QTRY_VERIFY(showsTrack(mapImage(window), descendingColor));
    saveScreenshot(window, QStringLiteral("track-slope-batch-rendered.png"));
}
void MapViewTest::selectsSlopeWithTouch_data()
{
    QTest::addColumn<bool>("relative");
    QTest::newRow("fixed") << false;
    QTest::newRow("relative") << true;
}
static void writeSlopeFixtures(const QString &trackPath, const QString &palettePath, bool relative)
{
    QVERIFY(QDir().mkpath(trackPath));
    QVERIFY(QDir().mkpath(palettePath));
    const QDir palettes(palettePath);
    QVERIFY(MapDownloadFixtures::writeFile(palettes.filePath("route_relative_slope_custom.txt"),
                                          "# Slope fractions\nNaN,10,20,30\n0,0,0,0,64\n1,200,0,0,192\n-1,0,255,0\n"));
    if (!relative) {
        QVERIFY(MapDownloadFixtures::writeFile(palettes.filePath("route_slope_custom.txt"),
                                              "NaN,10,20,30\n0,0,0,0,64\n0.1,200,0,0,192\n-1,0,255,0\n"));
    }
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>11</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>33</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>44</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(QDir(trackPath).filePath("slope.gpx"), gpx));
}

void MapViewTest::selectsSlopeWithTouch()
{
    QFETCH(bool, relative);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackPath = directory.filePath("tracks");
    writeSlopeFixtures(trackPath, directory.filePath("color-palette"), relative);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(trackPath);
    QCOMPARE(tracks.gradientPalettes("slope").size(), 2);
    const int row = tracks.rowForFile("slope.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    openTrackAppearance(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap("trackColoring"));
    QTRY_VERIFY(item("trackColoring-slope") && item("trackColoring-slope")->isVisible());
    QVERIFY(tap("trackColoring-slope"));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("slope"));
    QTRY_VERIFY(item("trackGradientPalette") && item("trackGradientPalette")->isVisible());
    QVERIFY(tap("trackGradientPalette"));
    QTRY_VERIFY(item("trackGradientPalette-custom") && item("trackGradientPalette-custom")->isVisible());
    QVERIFY(tap("trackGradientPalette-custom"));
    QTRY_COMPARE(item("trackGradientPalette")->property("currentValue").toString(), QStringLiteral("custom"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-slope.png"));
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    QVERIFY(tap("saveTrackAppearance"));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("custom"));
    // Read a separate copy of the actual file, not Tracks' in-memory state or
    // QSettings' cache for the original path.
    QFile persisted(QDir(trackPath).filePath("selection.ini"));
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const QByteArray persistedBytes = persisted.readAll();
    QVERIFY(!persistedBytes.isEmpty());
    const auto oraclePath = directory.filePath("persisted-oracle.ini");
    QVERIFY(MapDownloadFixtures::writeFile(oraclePath, persistedBytes));
    QSettings oracle(oraclePath, QSettings::IniFormat);
    const auto savedAppearance = oracle.value("appearance").toMap().value("slope.gpx").toMap();
    QCOMPARE(savedAppearance.value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(savedAppearance.value("gradientPalette").toString(), QStringLiteral("custom"));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors.size() == 5);
    const auto customColors = tracks.visibleSegments().first().colors;
    QCOMPARE(customColors.first(), qRgba(10, 20, 30, 255));
    const auto uphill = QColor::fromRgba(customColors.at(2));
    if (relative) {
        QVERIFY(uphill.red() >= 199);
        QVERIFY(uphill.alpha() >= 191);
    } else {
        QVERIFY(uphill.red() >= 98 && uphill.red() <= 100);
        QVERIFY(uphill.alpha() >= 126 && uphill.alpha() <= 128);
    }
    Tracks reopened(trackPath);
    QCOMPARE(reopened.appearance(reopened.rowForFile("slope.gpx")).value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("slope.gpx")).value("gradientPalette").toString(), QStringLiteral("custom"));
    QVERIFY(tracks.setBatchAppearance({"slope.gpx"}, {{"gradientPalette", "missing"}}));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors.size() == 5);
    const auto defaultColors = tracks.visibleSegments().first().colors;
    QCOMPARE(defaultColors.first(), qRgba(200, 200, 200, 255));
    QVERIFY(defaultColors.at(2) != customColors.at(2));

    QVERIFY(item("trackOverviewPage") && QMetaObject::invokeMethod(item("trackOverviewPage"), "closeRequested"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *select = window->findChild<QObject *>(QStringLiteral("selectTracksAction"));
    QVERIFY(select && QMetaObject::invokeMethod(select, "trigger"));
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    window->grabWindow();
    QVERIFY(tap("selectAllTracks"));
    QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 1);
    QVERIFY(tap("selectedTracksOptions"));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    QVERIFY(tap("setSelectedTrackAppearance"));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    QVERIFY(tap("batchTrackColoring"));
    QTRY_VERIFY(item("batchTrackColoring-slope") && item("batchTrackColoring-slope")->isVisible());
    QVERIFY(tap("batchTrackColoring-slope"));
    QTRY_VERIFY(item("batchTrackPalette") && item("batchTrackPalette")->isVisible());
    QVERIFY(tap("batchTrackPalette"));
    QTRY_VERIFY(item("batchTrackPalette-custom") && item("batchTrackPalette-custom")->isVisible());
    QVERIFY(tap("batchTrackPalette-custom"));
    QTRY_COMPARE(item("batchTrackPalette")->property("currentValue").toString(), QStringLiteral("custom"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-slope-palette.png"));
    auto *scroll = item("batchTrackAppearanceScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    const QPoint bottom = flick->mapToScene({flick->width() * .9, flick->height() * .9}).toPoint();
    const QPoint top = flick->mapToScene({flick->width() * .9, flick->height() * .1}).toPoint();
    for (int attempt = 0; attempt < 4 && !flick->property("atYEnd").toBool(); ++attempt) {
        auto swipe = QTest::touchEvent(window, touch, false);
        swipe.press(0, bottom, window).commit();
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(16);
            swipe.move(0, bottom + (top - bottom) * step / 8, window).commit();
        }
        swipe.release(0, top, window).commit();
        QTRY_VERIFY(!flick->property("moving").toBool());
    }
    QVERIFY(flick->property("atYEnd").toBool());
    QTRY_VERIFY(item("applyBatchTrackAppearance")
                && window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    saveScreenshot(window, QStringLiteral("phone-batch-track-slope-apply.png"));
    QVERIFY(tap("applyBatchTrackAppearance"));
    QTRY_COMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("custom"));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors == customColors);
    Tracks batchReopened(trackPath);
    QCOMPARE(batchReopened.appearance(batchReopened.rowForFile("slope.gpx")).value("gradientPalette").toString(),
             QStringLiteral("custom"));
}
namespace {
struct SlopeFiles
{
    QTemporaryDir directory;
    const QString trackPath = directory.filePath("tracks");
    const QDir trackFiles{trackPath};
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>10</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>20</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>40</ele></trkpt>
      </trkseg><trkseg>
      <trkpt lat="0.01" lon="0"><ele>60</ele></trkpt>
      <trkpt lat="0.01" lon="0.001"><ele>30</ele></trkpt>
      <trkpt lat="0.01" lon="0.002"><ele>20</ele></trkpt>
      <trkpt lat="0.01" lon="0.003"><ele>10</ele></trkpt>
      <trkpt lat="0.01" lon="0.004"><ele>0</ele></trkpt>
      </trkseg></trk></gpx>)";
    const QByteArray replacement = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>100</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>80</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>60</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>40</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>20</ele></trkpt>
      </trkseg></trk></gpx>)";

    void write(bool descending = false) const
    {
        QVERIFY(directory.isValid());
        const auto palettePath = directory.filePath("color-palette");
        QVERIFY(QDir().mkpath(trackPath));
        QVERIFY(QDir().mkpath(palettePath));
        QVERIFY(MapDownloadFixtures::writeFile(QDir(palettePath).filePath("route_relative_slope_custom.txt"),
                                              "-1,0,255,0\n0,0,0,0\n1,255,0,0\n"));
        QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("one.gpx"), descending ? replacement : gpx));
        QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("two.gpx"), gpx));
    }
};
}

void MapViewTest::slopeBatchAndFilter()
{
    SlopeFiles files;
    files.write();
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(files.trackPath);
    QVERIFY(tracks.setShown(tracks.rowForFile("one.gpx"), true));
    QVERIFY(tracks.setShown(tracks.rowForFile("two.gpx"), true));
    auto started = std::make_shared<QSemaphore>();
    auto release = std::make_shared<QSemaphore>();
    auto launches = std::make_shared<std::atomic<int>>(0);
    tracks.m_display->slopeForTesting().testHook = [started, release, launches] {
        if (++*launches == 1) {
            started->release();
            release->tryAcquire(1, 10000);
        }
    };
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "slope"}, {"gradientPalette", "custom"}}));
    QVERIFY(started->tryAcquire(1, 5000));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "slope"}, {"gradientPalette", "custom"}}));
    QCOMPARE(launches->load(), 1);
    release->release();
    QTRY_VERIFY(tracks.visibleSegments().size() == 4 && !tracks.visibleSegments()[3].colors.isEmpty());
    QCOMPARE(launches->load(), 2);
    auto segments = tracks.visibleSegments();
    for (const auto &segment : segments)
        QCOMPARE(segment.colors.size(), segment.points.size());
    // Both signs reach their own palette endpoint despite the steeper descent.
    for (qsizetype i = 0; i < segments.size(); i += 2) {
        const auto uphill = std::max_element(segments[i].colors.cbegin(), segments[i].colors.cend(),
                                             [](QRgb a, QRgb b) { return qRed(a) < qRed(b); });
        const auto downhill = std::max_element(segments[i + 1].colors.cbegin(), segments[i + 1].colors.cend(),
                                               [](QRgb a, QRgb b) { return qGreen(a) < qGreen(b); });
        QCOMPARE(*uphill, qRgb(255, 0, 0));
        QCOMPARE(*downhill, qRgb(0, 255, 0));
    }
    QVERIFY(tracks.setGpsFilterSettings("one.gpx", {{"altitude", QVariantList{10, 30}}}));
    QTRY_VERIFY(tracks.m_display->filterForTesting().results().contains("one.gpx"));
    QTRY_VERIFY(tracks.visibleSegments().size() == 4 && !tracks.visibleSegments()[3].colors.isEmpty());
    segments = tracks.visibleSegments();
    int filtered = 0;
    for (const auto &segment : segments) {
        QCOMPARE(segment.colors.size(), segment.points.size());
        if (segment.points.size() == 3)
            ++filtered;
    }
    QCOMPARE(filtered, 2);
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    for (const auto &segment : tracks.visibleSegments())
        QVERIFY(!segment.colors.isEmpty());
    Tracks reopened(files.trackPath);
    QCOMPARE(reopened.appearance(reopened.rowForFile("one.gpx")).value("coloring").toString(), QStringLiteral("speed"));
    QVERIFY(tracks.setGpsFilterSettings("one.gpx", {}));
}

void TrackFilterReentryTest::replacesSlopeSourceDuringCalculation()
{
    SlopeFiles files;
    files.write();
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(files.trackPath);
    QVERIFY(tracks.setShown(tracks.rowForFile("one.gpx"), true));
    QVERIFY(tracks.setShown(tracks.rowForFile("two.gpx"), true));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}, {"gradientPalette", "custom"}}));
    // Replace the source while the old calculation is in flight. Its result
    // must not be published under the same filename.
    auto replaceStarted = std::make_shared<QSemaphore>();
    auto replaceRelease = std::make_shared<QSemaphore>();
    auto replaceLaunches = std::make_shared<std::atomic<int>>(0);
    tracks.m_display->slopeForTesting().testHook = [replaceStarted, replaceRelease, replaceLaunches] {
        if (++*replaceLaunches == 1) {
            replaceStarted->release();
            replaceRelease->tryAcquire(1, 10000);
        }
    };
    QVERIFY(tracks.setBatchAppearance({"one.gpx"}, {{"coloring", "slope"}}));
    QVERIFY(replaceStarted->tryAcquire(1, 5000));
    QVERIFY(MapDownloadFixtures::writeFile(files.trackFiles.filePath("one.gpx"), files.replacement));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(files.trackFiles.filePath("one.gpx")));
    replaceRelease->release();
    QTRY_VERIFY(replaceLaunches->load() >= 2 && !tracks.m_display->slopeForTesting().running());
    QVERIFY(!tracks.m_display->slopeForTesting().results().value("one.gpx").segments.isEmpty());
    QVERIFY(tracks.m_display->slopeForTesting().results().value("one.gpx").segments.first()[1] < 0);
    QVERIFY(!tracks.visibleSegments().isEmpty());
    const auto replacementColors = tracks.visibleSegments().first().colors;
    QCOMPARE(replacementColors.size(), qsizetype(5));
}

void TrackFilterReentryTest::reloadsSlopeSourceBeforeDelivery()
{
    SlopeFiles files;
    files.write(true);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(files.trackPath);
    QVERIFY(tracks.setShown(tracks.rowForFile("one.gpx"), true));
    QVERIFY(tracks.setShown(tracks.rowForFile("two.gpx"), true));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}, {"gradientPalette", "custom"}}));
    QVERIFY(tracks.setBatchAppearance({"one.gpx"}, {{"coloring", "slope"}, {"gradientPalette", "custom"}}));
    QTRY_VERIFY(!tracks.m_display->slopeForTesting().running() && !tracks.visibleSegments().isEmpty()
                && tracks.visibleSegments().first().colors.size() == 5);
    const auto replacementColors = tracks.visibleSegments().first().colors;
    // Finish a calculation without delivering its queued result, then reload
    // identical bytes. Only the new calculation may publish the slope series.
    const auto download = QUrl::fromLocalFile(files.trackFiles.filePath("one.gpx"));
    tracks.refreshSlopeDisplay();
    QVERIFY(tracks.m_display->slopeForTesting().running());
    const auto finished = tracks.m_display->slopeForTesting().future();
    QElapsedTimer timeout;
    timeout.start();
    while (!finished.isFinished() && timeout.elapsed() < 5000)
        QTest::qSleep(1);
    QVERIFY(finished.isFinished());
    QVERIFY(finished.result().contains("one.gpx"));
    QVERIFY(tracks.m_display->slopeForTesting().running());
    auto reloadStarted = std::make_shared<QSemaphore>();
    auto reloadRelease = std::make_shared<QSemaphore>();
    tracks.m_display->slopeForTesting().testHook = [reloadStarted, reloadRelease] {
        reloadStarted->release();
        reloadRelease->tryAcquire(1, 10000);
    };
    bool prematureSeries = false;
    QObject observerContext;
    const auto observer = connect(&tracks, &Tracks::visibilityChanged, &observerContext, [&] {
        prematureSeries |= tracks.m_display->slopeForTesting().results().contains("one.gpx");
    });
    tracks.refreshDownloadedTrack(download);
    QTRY_VERIFY(reloadStarted->available() > 0);
    QVERIFY(!tracks.m_display->slopeForTesting().results().contains("one.gpx"));
    QVERIFY(!prematureSeries);
    QVERIFY(!tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.visibleSegments().first().colors.size(), qsizetype(0));
    disconnect(observer);
    tracks.m_display->slopeForTesting().testHook = {};
    reloadRelease->release();
    QTRY_VERIFY(!tracks.m_display->slopeForTesting().running() && tracks.m_display->slopeForTesting().results().contains("one.gpx"));
    QVERIFY(!tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.visibleSegments().first().colors, replacementColors);
    QVERIFY(tracks.removeTrackFile("one.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(files.trackFiles.filePath("one.gpx"), files.gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(files.trackFiles.filePath("one.gpx")));
    const int recreated = tracks.rowForFile("one.gpx");
    QVERIFY(recreated >= 0);
    QVERIFY(tracks.setShown(recreated, true));
    QVERIFY(tracks.setGradientAppearance(recreated, {}, "bold", "slope"));
    QTRY_VERIFY(!tracks.m_display->slopeForTesting().running()
                && !tracks.m_display->slopeForTesting().results().value("one.gpx").segments.isEmpty());
    QVERIFY(tracks.m_display->slopeForTesting().results().value("one.gpx").segments.first()[1] > 0);
}

void TrackFilterReentryTest::destroysLibraryDuringSlopeCalculation()
{
    SlopeFiles files;
    files.write();
    if (QTest::currentTestFailed())
        return;
    auto teardownStarted = std::make_shared<QSemaphore>();
    auto teardownRelease = std::make_shared<QSemaphore>();
    auto temporary = std::make_unique<Tracks>(files.trackPath);
    QVERIFY(temporary->setShown(temporary->rowForFile("one.gpx"), true));
    QVERIFY(temporary->setShown(temporary->rowForFile("two.gpx"), true));
    QVERIFY(temporary->setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    QTRY_VERIFY(!temporary->m_display->slopeForTesting().running());
    temporary->m_display->slopeForTesting().testHook = [teardownStarted, teardownRelease] {
        teardownStarted->release();
        teardownRelease->tryAcquire(1, 10000);
    };
    QVERIFY(temporary->setGradientAppearance(temporary->rowForFile("two.gpx"), {}, "bold", "slope"));
    QVERIFY(teardownStarted->tryAcquire(1, 5000));
    temporary.reset();
    teardownRelease->release();
}
