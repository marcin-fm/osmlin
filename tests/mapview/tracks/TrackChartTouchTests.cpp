#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "TrackChartTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"
#include "mapview/MainWindow.h"

#include <QByteArray>
#include <QPointer>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <cmath>

using namespace MapViewTestSupport;

namespace {

void applyChartChoice(QQuickWindow *window, QPointingDevice *touch, const char *selector,
                      std::initializer_list<const char *> choices)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name, bool checkSelection) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        QPointer<QQuickItem> button = item(name);
        QVERIFY(button);
        const auto checked = button->property("checked").toBool();
        const auto metric = QByteArray(name).startsWith("trackChartMetric-");
        const auto point = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        if (checkSelection)
            QTRY_VERIFY(button && button->property("checked").toBool() == (!metric || !checked));
    };

    tap(selector, false);
    if (QTest::currentTestFailed())
        return;
    QPointer<QObject> sheet = window->findChild<QObject *>(QStringLiteral("trackChartAxisSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet && sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    for (const auto *choice : choices) {
        tap(choice, true);
        if (QTest::currentTestFailed())
            return;
    }
    tap("applyTrackChartAxes", false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(sheet && !sheet->property("visible").toBool());
}

void cancelChartChoice(QQuickWindow *window, QPointingDevice *touch, const char *selector, const char *choice)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        const auto point = sceneCenter(item(name));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(selector);
    if (QTest::currentTestFailed())
        return;
    QPointer<QObject> sheet = window->findChild<QObject *>(QStringLiteral("trackChartAxisSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet && sheet->property("opened").toBool());
    tap(choice);
    if (QTest::currentTestFailed())
        return;
    QPointer<QQuickItem> selectedChoice = item(choice);
    QVERIFY(selectedChoice);
    QTRY_VERIFY(selectedChoice && selectedChoice->property("checked").toBool());
    tap("cancelTrackChartAxes");
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(sheet && !sheet->property("visible").toBool());
}

} // namespace

void MapViewTest::clearsLiveRouteChartSelection()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    const auto makeRoute = [](double lon) {
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (int i = 0; i < 3; ++i) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {0, lon + i * 0.001};
            point->elevation = 10 + i * 10;
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        return document;
    };
    planner->m_result.m_route.gpx = makeRoute(0);
    planner->m_planning.targets.m_destinationSet = true;
    planner->setState(RoutePlanner::Ready);
    emit planner->routeChanged();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("routeDirections") && item("routeDirections")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("routeDirections"), "clicked"));
    QTRY_VERIFY(item("routeDirectionsPage"));
    QVERIFY(layersReady(window));
    auto *elevation = window->findChild<QObject *>(QStringLiteral("routeElevationAction"));
    QVERIFY(elevation && QMetaObject::invokeMethod(elevation, "trigger"));
    QTRY_VERIFY(item("routeElevationPage"));
    QVERIFY(layersReady(window));
    auto *page = item("routeElevationPage");
    auto *plot = item("trackChartPlot");
    QVERIFY(plot && plot->isVisible());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(!page->property("selected").isNull());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto oldAnalysis = page->property("analysis").toMap();
    QVERIFY(page->setProperty("selectedSlope", true));
    planner->m_result.m_route.gpx = makeRoute(1);
    emit planner->routeChanged();
    QTRY_VERIFY(page->property("analysis").toMap() != oldAnalysis);
    QTRY_VERIFY(page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    QVERIFY(!item("showTrackChartPoint")->isEnabled());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(!page->property("selected").isNull());
    QVERIFY(page->setProperty("selectedSlope", true));
    planner->clear();
    QTRY_VERIFY(page->property("analysis").toMap().isEmpty());
    QTRY_VERIFY(page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    QVERIFY(!item("showTrackChartPoint")->isEnabled());
}

namespace {
struct ChartSession
{
    const QTemporaryDir &directory;
    Tracks tracks;

    explicit ChartSession(const QTemporaryDir &root)
        : directory(root), tracks(root.filePath(QStringLiteral("tracks")))
    {
    }

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    QQuickItem *plot = nullptr;
    QQuickItem *analysisPage = nullptr;
    QVariant savedAnalysis;
    QPointingDevice *touch = QTest::createTouchDevice();

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    void tap(const QPoint &point) const
    {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    }

    void chooseAxis(const char *choice) const
    {
        applyChartChoice(window, touch, "chooseTrackChartAxis", {choice});
    }

    void chooseMetrics(std::initializer_list<const char *> choices) const
    {
        applyChartChoice(window, touch, "chooseTrackChartMetrics", choices);
    }

    void open();
    void checkTrailingTimestamp();
    void checkAxisSelection();
    void checkGapFill();
    void checkSegmentSelection();
};

void ChartSession::open()
{
    QFile input(directory.filePath(QStringLiteral("afternoon.gpx")));
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>4</ele><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>9</ele><time>2026-11-30T12:00:30Z</time></trkpt>
            <trkpt lat="0" lon="0.0015"><ele>7</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>6</ele><time>2026-11-30T12:01:00Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(input.fileName())));
    tracks.setShown(0, false);

    window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());

    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackAnalysis") && item("openTrackAnalysis")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("openTrackAnalysis")));
    QTRY_VERIFY(item("trackChartPlot") && item("trackChartPlot")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    plot = item("trackChartPlot");
    analysisPage = item("trackAnalysisPage");
    QVERIFY(analysisPage);
    savedAnalysis = analysisPage->property("analysis");
}

void ChartSession::checkTrailingTimestamp()
{
    QFile trailingFile(directory.filePath(QStringLiteral("trailing.gpx")));
    QVERIFY(trailingFile.open(QIODevice::WriteOnly));
    const QByteArray trailingGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
      <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
      </trkseg></trk></gpx>)";
    QCOMPARE(trailingFile.write(trailingGpx), trailingGpx.size());
    trailingFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(trailingFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("trailing.gpx")))));
    const auto originalMetric = analysisPage->property("metric");
    cancelChartChoice(window, touch, "chooseTrackChartMetrics", "trackChartMetric-slope");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(analysisPage->property("metric"), originalMetric);
    QVERIFY(!analysisPage->property("combined").toBool());
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.1)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto trailingTime = QDateTime::fromString(QStringLiteral("2026-12-01T01:01:00Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(trailingTime.time(), QLocale::LongFormat)));
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("3 m")));
    saveScreenshot(window, QStringLiteral("track-analysis-trailing-missing.png"));
}

void ChartSession::checkAxisSelection()
{
    const auto focusByTab = [&](const char *name) {
        for (int i = 0; i < 12; ++i) {
            if (window->activeFocusItem() && window->activeFocusItem()->objectName() == QLatin1String(name))
                return true;
            QTest::keyClick(window, Qt::Key_Tab);
            QTest::qWait(50);
        }
        return false;
    };
    tap(sceneCenter(item("chooseTrackChartAxis")));
    QTRY_VERIFY(item("trackChartAxis-timestamp") && item("trackChartAxis-timestamp")->isVisible());
    QVERIFY(focusByTab("trackChartAxis-timestamp"));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("trackChartAxis-timestamp")->property("checked").toBool());
    QVERIFY(focusByTab("applyTrackChartAxes"));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    chooseAxis("trackChartAxis-distance");
    if (QTest::currentTestFailed())
        return;
    tap(sceneCenter(item("chooseTrackChartMetrics")));
    QTRY_VERIFY(item("trackChartMetric-slope") && item("trackChartMetric-slope")->isVisible());
    QVERIFY(focusByTab("trackChartMetric-slope"));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("trackChartMetric-slope")->property("checked").toBool());
    QVERIFY(focusByTab("applyTrackChartAxes"));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(analysisPage->property("combined").toBool());
    chooseMetrics({"trackChartMetric-slope"});
    if (QTest::currentTestFailed())
        return;
    checkTrailingTimestamp();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    chooseAxis("trackChartAxis-distance");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("distance"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.75, plot->height() / 2)).toPoint());
    auto *show = item("showTrackChartPoint");
    QTRY_VERIFY(show && show->isEnabled());
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(!show->isEnabled());
    chooseAxis("trackChartAxis-distance");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("distance"));
    chooseMetrics({"trackChartMetric-elevation", "trackChartMetric-slope"});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("metric").toString(), QStringLiteral("slope"));
    chooseMetrics({"trackChartMetric-slope", "trackChartMetric-speed"});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("metric").toString(), QStringLiteral("speed"));
    chooseAxis("trackChartAxis-elapsed");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("elapsed"));
    chooseMetrics({"trackChartMetric-speed", "trackChartMetric-elevation"});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("metric").toString(), QStringLiteral("elevation"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.85)).toPoint());
    QTRY_VERIFY(show && show->isEnabled());
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("0:00:30")));
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(show->isEnabled());
    const QSize originalSize = window->size();
    const bool originalCompact = analysisPage->property("compactLayout").toBool();
    for (const int width : {360, 720}) {
        window->resize(width, 580);
        QTRY_COMPARE(window->width(), width);
        auto *start = item("trackChartAxisStart");
        auto *end = item("trackChartAxisEnd");
        QVERIFY(start && end);
        QTRY_VERIFY(start->mapToScene(QPointF(start->width(), 0)).x()
                    <= end->mapToScene(QPointF(0, 0)).x());
        QVERIFY(start->property("text").toString().size() > 0);
        QVERIFY(end->property("text").toString().size() > 0);
    }
    window->resize(originalSize);
    QTRY_COMPARE(window->size(), originalSize);
    QTRY_COMPARE(analysisPage->property("compactLayout").toBool(), originalCompact);
    const auto selectedTime = QDateTime::fromString(QStringLiteral("2026-11-30T12:00:30Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(selectedTime.time(), QLocale::LongFormat)));
    saveScreenshot(window, QStringLiteral("track-analysis-time-of-day.png"));
    QVERIFY(show->isEnabled());
    QCOMPARE(item("trackAnalysisPage")->property("sectionCount").toInt(), 2);
    chooseAxis("trackChartAxis-distance");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("distance"));
    QVERIFY(show->isEnabled());
    chooseMetrics({"trackChartMetric-slope"});
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("trackAnalysisPage")->property("combined").toBool());
    QVERIFY(item("trackChartSlopeRange")->isVisible());
    QVariant gap;
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, gap),
                                      Q_ARG(double, -1.0)));
    QVERIFY(gap.isNull());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("Slope ")));
    saveScreenshot(window, QStringLiteral("track-analysis-combined.png"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.85)).toPoint());
    QVERIFY(show->isEnabled());
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(show->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-track-analysis.png"));

    window->resize(300, 720);
    const auto labelFits = [&](const char *name, const QString &text) {
        auto *label = item(name);
        return label && label->isVisible() && label->property("text").toString() == text
            && !label->property("truncated").toBool() && label->property("lineCount").toInt() == 1
            && label->property("contentWidth").toReal() <= label->width() + 1
            && label->property("contentHeight").toReal() <= label->height() + 1
            && window->contentItem()->boundingRect().contains(label->mapRectToScene(label->boundingRect()));
    };
    QTRY_VERIFY(analysisPage->width() <= 300);
    QTRY_VERIFY(labelFits("chooseTrackChartMetricsLabel", QStringLiteral("Altitude/Slope")));
    QTRY_VERIFY(labelFits("chooseTrackChartAxisLabel", QStringLiteral("Time of day")));
}

void ChartSession::checkGapFill()
{
    QFile gapFile(directory.filePath(QStringLiteral("filled-gap.gpx")));
    QVERIFY(gapFile.open(QIODevice::WriteOnly));
    const QByteArray gapGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>50</ele></trkpt>
      <trkpt lat="0" lon="0.002"></trkpt>
      <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>50</ele></trkpt>
      </trkseg></trk></gpx>)";
    QCOMPARE(gapFile.write(gapGpx), gapGpx.size());
    gapFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(gapFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("filled-gap.gpx")))));
    QTRY_COMPARE(analysisPage->property("sectionCount").toInt(), 2);
    QVERIFY(layersReady(window));
    const auto filledSectionsWithoutBridge = [&] {
        const QImage frame = window->grabWindow();
        if (frame.isNull())
            return false;
        const auto colorAt = [&](qreal x) {
            const auto scene = plot->mapToScene(QPointF(plot->width() * x, plot->height() * 0.75));
            const auto pixel = (scene * frame.devicePixelRatio()).toPoint();
            return frame.rect().contains(pixel) ? frame.pixelColor(pixel) : QColor();
        };
        const QColor left = colorAt(0.125);
        const QColor gap = colorAt(0.5);
        const QColor right = colorAt(0.875);
        const QColor highlight = plot->property("highlight").value<QColor>();
        if (!left.isValid() || !gap.isValid() || !right.isValid() || !highlight.isValid())
            return false;
        const auto blended = [&](const QColor &actual) {
            return qAbs(actual.red() - (gap.red() + highlight.red()) / 2) <= 8
                && qAbs(actual.green() - (gap.green() + highlight.green()) / 2) <= 8
                && qAbs(actual.blue() - (gap.blue() + highlight.blue()) / 2) <= 8;
        };
        const auto difference = qMax(qAbs(highlight.red() - gap.red()),
                                qMax(qAbs(highlight.green() - gap.green()),
                                     qAbs(highlight.blue() - gap.blue())));
        return difference > 40 && blended(left) && blended(right);
    };
    QTRY_VERIFY_WITH_TIMEOUT(filledSectionsWithoutBridge(), 10000);
    saveScreenshot(window, QStringLiteral("track-analysis-filled-gap.png"));
}

void ChartSession::checkSegmentSelection()
{
    checkGapFill();
    if (QTest::currentTestFailed())
        return;
    tap(plot->mapToScene(QPointF(plot->width() * 0.15, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    QVERIFY(analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF().x() < 0.0025);
    tap(plot->mapToScene(QPointF(plot->width() * 0.85, plot->height() / 2)).toPoint());
    QTRY_VERIFY(analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF().x() > 0.0025);
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    QFile segmentsFile(directory.filePath(QStringLiteral("segments.gpx")));
    QVERIFY(segmentsFile.open(QIODevice::WriteOnly));
    const QByteArray segmentsGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
      <trkseg><trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg>
      <trkseg><trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T00:59:00Z</time></trkpt>
      <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg>
      </trk></gpx>)";
    QCOMPARE(segmentsFile.write(segmentsGpx), segmentsGpx.size());
    segmentsFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(segmentsFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("segments.gpx")))));
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto selectedGapTime = QDateTime::fromString(QStringLiteral("2026-12-01T01:02:00Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(selectedGapTime.time(), QLocale::LongFormat)));
    saveScreenshot(window, QStringLiteral("track-analysis-segment-clock.png"));
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    chooseAxis("trackChartAxis-distance");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("distance"));
    auto *show = item("showTrackChartPoint");
    QVERIFY(show);
    chooseMetrics({"trackChartMetric-slope"});
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(analysisPage->property("combined").toBool());
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    QFile missingTimeFile(directory.filePath(QStringLiteral("segments-missing-time.gpx")));
    QVERIFY(missingTimeFile.open(QIODevice::WriteOnly));
    auto missingTimeGpx = segmentsGpx;
    missingTimeGpx.replace("<time>2026-12-01T01:00:00Z</time>", "");
    QCOMPARE(missingTimeFile.write(missingTimeGpx), missingTimeGpx.size());
    missingTimeFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(missingTimeFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("segments-missing-time.gpx")))));
    QVERIFY(analysisPage->property("combined").toBool());
    QCOMPARE(analysisPage->property("extent").toDouble(), 120000.0);
    const auto combinedOrigin = analysisPage->property("axisStart").toDouble();
    QVariant lateSlope;
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, lateSlope),
                                      Q_ARG(double, combinedOrigin + 90000.0)));
    QVERIFY(!lateSlope.isNull());
    saveScreenshot(window, QStringLiteral("track-analysis-combined-missing-time.png"));
    chooseAxis("trackChartAxis-elapsed");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("elapsed"));
    QCOMPARE(analysisPage->property("extent").toDouble(), 120.0);
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, lateSlope),
                                      Q_ARG(double, 90.0)));
    QVERIFY(!lateSlope.isNull());
    chooseAxis("trackChartAxis-timestamp");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    chooseMetrics({"trackChartMetric-elevation"});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(analysisPage->property("metric").toString(), QStringLiteral("slope"));
    QCOMPARE(analysisPage->property("extent").toDouble(), 120000.0);
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() / 2)).toPoint());
    QTRY_VERIFY(show->isEnabled());
    const auto selectedLocation = analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF();
    QVERIFY(selectedLocation.x() >= 0.002);
    saveScreenshot(window, QStringLiteral("track-analysis-general-slope.png"));
    tap(sceneCenter(show));
    QTRY_VERIFY(tracks.isShown(0));
    QTRY_VERIFY(QLineF(map->center(), selectedLocation).length() < 0.00001);
    QTRY_VERIFY(!item("trackAnalysisPage"));
    QTRY_VERIFY(item("placePanel")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-chart-point.png"));
}
}

void MapViewTest::selectsTrackChartPointWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ChartSession session(directory);
    session.open();
    if (!QTest::currentTestFailed())
        session.checkAxisSelection();
}

void TrackChartTest::selectsSegmentedChartPointWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ChartSession session(directory);
    session.open();
    if (!QTest::currentTestFailed())
        session.checkSegmentSelection();
}

void MapViewTest::selectsCombinedSlopeOnlyWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(directory.filePath(QStringLiteral("missing.gpx")));
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
      <trkseg><trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T00:59:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:00:00Z</time></trkpt></trkseg>
      <trkseg><trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(input.fileName())));
    const int row = tracks.rowForFile(QStringLiteral("missing.gpx"));
    QVERIFY(row >= 0);
    tracks.setShown(row, false);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("missing.gpx"));
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackAnalysis") && item("openTrackAnalysis")->isVisible());
    QVERIFY(layersReady(window));
    tap(sceneCenter(item("openTrackAnalysis")));
    QTRY_VERIFY(item("trackChartPlot") && item("trackChartPlot")->isVisible());
    QVERIFY(layersReady(window));
    auto *page = item("trackAnalysisPage");
    QCOMPARE(page->property("trackRow").toInt(), row);
    auto *plot = item("trackChartPlot");
    applyChartChoice(window, touch, "chooseTrackChartMetrics", {"trackChartMetric-slope"});
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(page->property("combined").toBool());
    applyChartChoice(window, touch, "chooseTrackChartAxis", {"trackChartAxis-timestamp"});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(page->property("axis").toString(), QStringLiteral("timestamp"));
    const auto sections = page->property("sections").toList();
    const auto slopeSections = page->property("slopeSections").toList();
    QVERIFY(!sections.isEmpty() && !slopeSections.isEmpty());
    const auto elevation = sections.first().toList();
    QVERIFY(elevation.size() >= 2);
    const auto a = elevation.first().toMap().value(QStringLiteral("timestamp")).toDouble();
    const auto b = elevation.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    QVERIFY(b > a);
    const auto slope = slopeSections.first().toList();
    const double overlap = (a + b) / 2;
    QVERIFY(overlap > slope.first().toMap().value(QStringLiteral("timestamp")).toDouble());
    QVERIFY(overlap < slope.last().toMap().value(QStringLiteral("timestamp")).toDouble());
    const double origin = page->property("axisStart").toDouble();
    const double extent = page->property("extent").toDouble();
    const double inset = plot->property("inset").toDouble();
    const auto tapTime = [&](double value) {
        const double x = inset + (value - origin) / extent * (plot->width() - 2 * inset);
        tap(plot->mapToScene(QPointF(x, plot->height() / 2)).toPoint());
    };
    tapTime(overlap);
    QTRY_VERIFY(!page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    const double lastElevation = elevation.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    const double lastSlope = slope.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    QVERIFY(lastSlope > lastElevation);
    tapTime((lastSlope + lastElevation) / 2);
    QTRY_VERIFY(page->property("selectedSlope").toBool());
    const auto selected = page->property("selected").toMap();
    const auto location = selected.value(QStringLiteral("location")).toPointF();
    QVERIFY(location.x() >= 0.002);
    const auto text = item("trackChartSelection")->property("text").toString();
    QVERIFY(text.contains(QStringLiteral("Elevation unavailable")));
    QVERIFY(text.contains(QStringLiteral("Slope ") + QLocale().toString(selected.value(QStringLiteral("value")).toDouble(), 'f', 1) + QStringLiteral("%")));
    saveScreenshot(window, QStringLiteral("track-analysis-combined-slope-only.png"));
    auto *show = item("showTrackChartPoint");
    QVERIFY(show && show->isEnabled());
    tap(sceneCenter(show));
    QTRY_VERIFY(tracks.isShown(row));
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    QTRY_VERIFY(!item("trackAnalysisPage"));
    QTRY_VERIFY(item("placePanel")->isVisible());
}
