#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "TrackChartTest.h"
#include "library/TrackVisibilityFailureTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "routing/RouteProvider.h"
#include "tracks/TrackList.h"

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <cmath>

using namespace MapViewTestSupport;

static void checkTimeAndDistanceIntervals(Tracks &tracks)
{
    const auto rows = [&tracks] { return tracks.intervals(0).value(QStringLiteral("rows")).toList(); };
    const auto byTime = rows();
    QCOMPARE(byTime.size(), 4);
    for (int i = 0; i < 3; ++i)
        QCOMPARE(byTime.at(i).toMap().value(QStringLiteral("time")).toDouble(), 30);
    const auto firstEnd = byTime.first().toMap().value(QStringLiteral("end")).toPointF();
    QVERIFY(std::abs(std::abs(firstEnd.x()) - 180) < 0.000001);
    QCOMPARE(firstEnd, byTime.at(1).toMap().value(QStringLiteral("start")).toPointF());
    QCOMPARE(byTime.last().toMap().value(QStringLiteral("time")).toDouble(), 0);
    const QPointF secondSection(1, 1);
    QCOMPARE(byTime.last().toMap().value(QStringLiteral("start")).toPointF(), secondSection);
    QCOMPARE(tracks.intervals(0).value(QStringLiteral("truncated")).toBool(), false);
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("distance"), 100));
    const auto byDistance = rows();
    QCOMPARE(byDistance.size(), 6);
    QCOMPARE(byDistance.first().toMap().value(QStringLiteral("distance")).toDouble(), 100);
    QCOMPARE(byDistance.at(4).toMap().value(QStringLiteral("start")).toPointF(), secondSection);
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("time"), 15.5));
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("distance"), 0));
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("distance"), qInf()));
    QCOMPARE(rows(), byDistance);
}

static void checkSegmentIntervalRevision(Tracks &tracks, const QTemporaryDir &directory,
                                         const QByteArray &gpx)
{
    const auto segments = tracks.overview(0).value(QStringLiteral("segmentChoices")).toList();
    QCOMPARE(segments.size(), 2);
    const auto firstSegment = segments.first().toMap();
    const auto secondSegment = segments.last().toMap();
    const auto firstChart = tracks.segmentChart(0, firstSegment);
    const auto secondChart = tracks.segmentChart(0, secondSegment);
    QCOMPARE(firstChart.value(QStringLiteral("elapsed")).toDouble(), 90);
    QCOMPARE(secondChart.value(QStringLiteral("elapsed")).toDouble(), 0);
    QCOMPARE(firstChart.value(QStringLiteral("endTimestamp")).toLongLong()
                 - firstChart.value(QStringLiteral("startTimestamp")).toLongLong(), 90000);
    QCOMPARE(secondChart.value(QStringLiteral("startTimestamp")).toLongLong(), 0);
    QCOMPARE(tracks.segmentIntervals(0, firstSegment, QStringLiteral("time"), 30)
                 .value(QStringLiteral("rows")).toList().size(), 3);
    QCOMPARE(tracks.segmentIntervals(0, secondSegment, QStringLiteral("time"), 30)
                 .value(QStringLiteral("rows")).toList().size(), 1);
    QVERIFY(tracks.segmentIntervals(0, firstSegment, QStringLiteral("distance"), 0).isEmpty());
    auto stale = firstSegment;
    stale.insert(QStringLiteral("revision"), QByteArray("stale"));
    QVERIFY(tracks.segmentChart(0, stale).isEmpty());
    QVERIFY(tracks.segmentIntervals(0, stale, QStringLiteral("time"), 30).isEmpty());
    QFile imported(directory.filePath(QStringLiteral("tracks/weekend.gpx")));
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), gpx);
    imported.close();
    QVERIFY(imported.open(QIODevice::Append));
    QCOMPARE(imported.write("\n"), qint64(1));
    imported.close();
    QVERIFY(tracks.segmentChart(0, firstSegment).isEmpty());
    QVERIFY(tracks.segmentIntervals(0, firstSegment, QStringLiteral("time"), 30).isEmpty());
}

void MapViewTest::splitsTrackIntervals()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("weekend.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><split_type>time</split_type><split_interval>30</split_interval></extensions>
        <trk><trkseg>
            <trkpt lat="0" lon="179.999"><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="0" lon="-179.998"><time>2026-11-30T12:01:30Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.001"/>
        </trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QVERIFY(tracks.intervals(-1).isEmpty());
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("type")).toString(), QStringLiteral("time"));
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("interval")).toDouble(), 30);
    checkSegmentIntervalRevision(tracks, directory, gpx);
    if (QTest::currentTestFailed())
        return;
    checkTimeAndDistanceIntervals(tracks);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!tracks.renameTrack(0, QStringLiteral("Renamed")).isEmpty());
    Tracks reopened(path);
    QCOMPARE(reopened.splitOptions(0), tracks.splitOptions(0));
    QCOMPARE(reopened.intervals(0), tracks.intervals(0));
    QVERIFY(reopened.setSplitOptions(0, QStringLiteral("no_split"), 0));
    QVERIFY(reopened.intervals(0).isEmpty());
    Tracks disabled(path);
    QCOMPARE(disabled.splitOptions(0).value(QStringLiteral("type")).toString(), QStringLiteral("no_split"));
    QVERIFY(disabled.intervals(0).isEmpty());

    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::KilometersMeters),
             (QList<double>{20, 50, 100, 200, 500, 1000, 2000, 5000, 10000}));
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesMeters).at(4), 402.336);
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesFeet).at(4), 402.336);
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesYards).at(4), 402.336);
}

void MapViewTest::splitsTrackByElevation()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("hills.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><split_type>uphill_downhill</split_type></extensions>
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>100</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>130</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>160</ele></trkpt>
            <trkpt lat="0" lon="0.00201"><ele>900</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>190</ele></trkpt>
            <trkpt lat="0" lon="0.004"><ele>170</ele></trkpt>
            <trkpt lat="0" lon="0.005"><ele>140</ele></trkpt>
            <trkpt lat="0" lon="0.006"><ele>100</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.001"/>
            <trkpt lat="1" lon="1.002"/><trkpt lat="1" lon="1.003"/>
        </trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    const auto type = QStringLiteral("uphill_downhill");
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("type")).toString(), type);
    const auto result = tracks.intervals(0);
    const auto rows = result.value(QStringLiteral("rows")).toList();
    QCOMPARE(rows.size(), 2);
    QVERIFY(!result.value(QStringLiteral("truncated")).toBool());
    const auto uphill = rows.first().toMap();
    const auto downhill = rows.last().toMap();
    QCOMPARE(uphill.value(QStringLiteral("title")).toString(), QStringLiteral("Uphill 1"));
    QCOMPARE(downhill.value(QStringLiteral("title")).toString(), QStringLiteral("Downhill 1"));
    QVERIFY(uphill.value(QStringLiteral("grade")).toDouble() > 0);
    QVERIFY(uphill.value(QStringLiteral("grade")).toDouble() < 70);
    QVERIFY(downhill.value(QStringLiteral("grade")).toDouble() < 0);
    QCOMPARE(downhill.value(QStringLiteral("start")), uphill.value(QStringLiteral("end")));
    QCOMPARE(downhill.value(QStringLiteral("end")).toPointF(), QPointF(0.006, 0));
    const auto overview = tracks.overview(0);
    // The reversals beside the rejected 900 m spike leave 160 m as the smoothed summit.
    QCOMPARE(overview.value("elevationGain").toDouble(), 60);
    QCOMPARE(overview.value("elevationLoss").toDouble(), 60);
    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    for (const QString type : {QStringLiteral("UPHILL"), QStringLiteral("DOWNHILL")}) {
        list.setOrganization({{"type", type}, {"stepSize", 50}});
        QCOMPARE(list.groups().size(), 1);
        QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("50"));
    }
    QVERIFY(tracks.setSplitOptions(0, type, 0));
    Tracks reopened(path);
    QCOMPARE(reopened.intervals(0), result);
}

void TrackChartTest::isolatesSparseElevationSegments()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    // Each segment is approximated independently; sparse and missing
    // elevation data do not invent climbs or bridge segment boundaries.
    QFile cases(directory.filePath(QStringLiteral("elevation-cases.gpx")));
    QVERIFY(cases.open(QIODevice::WriteOnly));
    const QByteArray caseGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>0</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>10</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>20</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>100</ele></trkpt>
            <trkpt lat="1" lon="1.001"><ele>90</ele></trkpt>
            <trkpt lat="1" lon="1.002"><ele>80</ele></trkpt>
            <trkpt lat="1" lon="1.003"><ele>70</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="2" lon="2"><ele>500</ele></trkpt>
            <trkpt lat="2" lon="2.001"><ele>600</ele></trkpt>
            <trkpt lat="2" lon="2.002"><ele>700</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="3" lon="3"/>
            <trkpt lat="3" lon="3.001"><ele>10</ele></trkpt>
            <trkpt lat="3" lon="3.002"><ele>20</ele></trkpt>
            <trkpt lat="3" lon="3.003"><ele>30</ele></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(cases.write(caseGpx), caseGpx.size());
    cases.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(cases.fileName())));
    const auto summary = tracks.overview(tracks.rowForFile(QStringLiteral("elevation-cases.gpx")));
    QCOMPARE(summary.value("elevationGain").toDouble(), 30);
    QCOMPARE(summary.value("elevationLoss").toDouble(), 30);
    QCOMPARE(summary.value("minElevation").toDouble(), 0);
    QCOMPARE(summary.value("maxElevation").toDouble(), 700);
}

static void writeTimedTrack(const QString &path)
{
    QFile input(path);
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="56.92607" lon="24.159547"><ele>5</ele><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="56.926096667" lon="24.160031333"><ele>12</ele><time>2026-11-30T12:00:15Z</time></trkpt>
            <trkpt lat="56.926123333" lon="24.160515667"><ele>18</ele><time>2026-11-30T12:00:30Z</time></trkpt>
            <trkpt lat="56.92615" lon="24.1610"><ele>25</ele><time>2026-11-30T12:00:45Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
}

void MapViewTest::splitDialogLandscapeTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("synthetic.gpx"));
    writeTimedTrack(path);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
    const auto originalOptions = tracks.splitOptions(0);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("trackSplit") && item("trackSplit")->isVisible());
    const auto openAndChoose = [&] {
        tap(sceneCenter(item("trackSplit")));
        QTRY_VERIFY(item("trackSplitType") && item("trackSplitType")->isVisible());
        auto *type = item("trackSplitType");
        auto *popup = type->property("popup").value<QObject *>();
        QVERIFY(popup);
        tap(sceneCenter(type));
        QTRY_VERIFY(popup->property("visible").toBool());
        auto *choices = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(choices);
        auto *timed = sceneItem(choices, QStringLiteral("trackSplitType-time"));
        QTRY_VERIFY(timed && timed->isVisible());
        tap(sceneCenter(timed));
        QTRY_COMPARE(item("trackSplitInterval")->property("currentValue").toDouble(), 15);
    };
    openAndChoose();
    if (QTest::currentTestFailed()) return;
    window->resize(640, 280);
    QTRY_COMPARE(window->height(), 280);
    window->resize(640, 244);
    QTRY_COMPARE(window->height(), 244);
    QTest::qWait(300);
    auto *apply = item("saveTrackSplit");
    auto *cancel = item("cancelTrackSplit");
    QVERIFY(apply && cancel && apply->isVisible() && cancel->isVisible());
    const auto rect = [](QQuickItem *control) {
        return QRectF(control->mapToScene(QPointF()), QSizeF(control->width(), control->height()));
    };
    QVERIFY(window->contentItem()->contains(sceneCenter(apply)));
    QVERIFY(window->contentItem()->contains(sceneCenter(cancel)));
    QVERIFY(!rect(apply).intersects(rect(cancel)));
    saveScreenshot(window, QStringLiteral("landscape-track-split.png"));
    tap(sceneCenter(cancel));
    QTRY_VERIFY(!item("trackSplitType") || !item("trackSplitType")->isVisible());
    QCOMPARE(tracks.splitOptions(0), originalOptions);
    window->resize(640, 280);
    QTRY_COMPARE(window->height(), 280);
    window->resize(390, 720);
    QTRY_COMPARE(window->height(), 720);
    openAndChoose();
    if (QTest::currentTestFailed()) return;
    window->resize(640, 244);
    QTRY_COMPARE(window->height(), 244);
    QTest::qWait(300);
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_COMPARE(tracks.splitOptions(0).value(QStringLiteral("type")).toString(), QStringLiteral("time"));
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("interval")).toDouble(), 15);
    QCOMPARE(tracks.intervals(0).value(QStringLiteral("rows")).toList().size(), 3);
}

template<class Find, class Tap>
static void chooseSegmentTimeInterval(QQuickWindow *window, const Find &item, const Tap &tap,
                                      QAccessibleInterface *&accessibleInterval)
{
    QTRY_VERIFY(item("splitTrackSegment-0") && item("splitTrackSegment-0")->isVisible());
    tap(sceneCenter(item("splitTrackSegment-0")));
    QTRY_VERIFY(item("trackSplitType") && item("trackSplitType")->isVisible());
    QQuickItem *segmentType = item("trackSplitType");
    auto *segmentPopup = segmentType->property("popup").value<QObject *>();
    QVERIFY(segmentPopup);
    tap(sceneCenter(segmentType));
    QTRY_VERIFY(segmentPopup->property("visible").toBool());
    auto *segmentChoices = segmentPopup->property("contentItem").value<QQuickItem *>();
    QVERIFY(segmentChoices);
    auto *segmentTime = sceneItem(segmentChoices, QStringLiteral("trackSplitType-time"));
    QTRY_VERIFY(segmentTime && segmentTime->isVisible());
    tap(sceneCenter(segmentTime));
    QTRY_COMPARE(item("trackSplitInterval")->property("currentValue").toDouble(), 15);
    accessibleInterval = QAccessible::queryAccessibleInterface(item("trackSplitInterval"));
    QVERIFY(accessibleInterval);
    QCOMPARE(accessibleInterval->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Time interval"));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("trackInterval-1") && item("trackInterval-1")->isVisible());
    if (!window->findChild<MapView *>()->mapAvailable()) {
        auto *result = item("trackInterval-1");
        auto *accessibleResult = QAccessible::queryAccessibleInterface(result);
        QVERIFY(accessibleResult);
        QCOMPARE(accessibleResult->role(), QAccessible::StaticText);
        QCOMPARE(accessibleResult->text(QAccessible::Name), result->property("text").toString());
        tap(sceneCenter(result));
        QVERIFY(result->isVisible());
    }
    saveScreenshot(window, QStringLiteral("phone-track-segment-intervals.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("trackInterval-1") || !item("trackInterval-1")->isVisible());
}

void MapViewTest::selectsTrackIntervalWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("morning.gpx"));
    writeTimedTrack(path);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
    tracks.setShown(0, false);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showMaximized();
    QTRY_VERIFY(window->visibility() == QWindow::Maximized || window->visibility() == QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackSplit") && item("trackSplit")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(!map->mapAvailable());
    QAccessibleInterface *accessibleInterval = nullptr;
    chooseSegmentTimeInterval(window, item, tap, accessibleInterval);
    if (QTest::currentTestFailed())
        return;
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    tap(sceneCenter(item("trackSplit")));
    QTRY_VERIFY(item("trackSplitType") && item("trackSplitType")->isVisible());
    auto *type = item("trackSplitType");
    auto *popup = type->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *byElevation = sceneItem(choices, QStringLiteral("trackSplitType-uphill_downhill"));
    QTRY_VERIFY(byElevation && byElevation->isVisible());
    tap(sceneCenter(byElevation));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_VERIFY(!item("trackSplitInterval")->isVisible());
    const auto settings = directory.filePath(QStringLiteral("tracks/selection.ini"));
    const auto parkedSettings = settings + QStringLiteral(".parked");
    QVERIFY(QFile::rename(settings, parkedSettings));
    QVERIFY(QDir().mkdir(settings));
    tap(sceneCenter(item("saveTrackSplit")));
    auto *splitError = item("trackSplitError");
    QTRY_VERIFY(splitError && splitError->isVisible());
    auto *accessibleSplitError = QAccessible::queryAccessibleInterface(splitError);
    QVERIFY(accessibleSplitError);
    QCOMPARE(accessibleSplitError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleSplitError->text(QAccessible::Name), tracks.error());
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(parkedSettings, settings));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("openTrackIntervals") && item("openTrackIntervals")->isVisible());
    tap(sceneCenter(item("openTrackIntervals")));
    QTRY_VERIFY(item("trackInterval-0") && item("trackInterval-0")->isVisible());
    QVERIFY(item("trackInterval-0")->property("text").toString().startsWith(QStringLiteral("Uphill 1:")));
    saveScreenshot(window, QStringLiteral("phone-track-slope.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("trackInterval-0") || !item("trackInterval-0")->isVisible());
    tap(sceneCenter(item("trackSplit")));
    QTRY_VERIFY(type->isVisible());
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *distance = sceneItem(choices, QStringLiteral("trackSplitType-distance"));
    QTRY_VERIFY(distance && distance->isVisible());
    tap(sceneCenter(distance));
    QTRY_COMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Distance interval"));
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *timed = sceneItem(choices, QStringLiteral("trackSplitType-time"));
    QTRY_VERIFY(timed && timed->isVisible());
    tap(sceneCenter(timed));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_COMPARE(item("trackSplitInterval")->property("currentValue").toDouble(), 15);
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Time interval"));
    saveScreenshot(window, QStringLiteral("phone-track-split.png"));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("openTrackIntervals") && item("openTrackIntervals")->isVisible());
    tap(sceneCenter(item("openTrackIntervals")));
    QTRY_VERIFY(item("trackInterval-1") && item("trackInterval-1")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-intervals.png"));
    tap(sceneCenter(item("trackInterval-1")));
    QTRY_VERIFY(tracks.isShown(0));
    const QPointF expected(24.160031333, 56.926096667);
    QTRY_VERIFY(QLineF(map->center(), expected).length() < 0.00001);
    QTRY_VERIFY(item("placePanel")->isVisible());
}

void MapViewTest::joinsSinglePointTrackSegments()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("survey.gpx")));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><is_join_segments>true</is_join_segments></extensions>
        <trk><trkseg/><trkseg>
            <trkpt lat="0" lon="0"><time>2026-11-30T12:00:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="0" lon="0.001"><time>2026-11-30T12:01:00Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QVERIFY(!tracks.setJoinSegments(-1, true));
    QVERIFY(tracks.overview(0).value(QStringLiteral("canJoinSegments")).toBool());
    QVERIFY(!tracks.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.overview(0).value(QStringLiteral("duration")).toDouble(), 0);
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("time"), 30));
    QVERIFY(tracks.intervals(0).value(QStringLiteral("rows")).toList().isEmpty());

    // Block the settings file, so a failed update must leave the track unchanged.
    const auto ini = QDir(path).filePath(QStringLiteral("selection.ini"));
    const auto movedIni = ini + QStringLiteral(".bak");
    QVERIFY(QFile::rename(ini, movedIni));
    QVERIFY(QDir().mkdir(ini));
    QVERIFY(!tracks.setJoinSegments(0, true));
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(!tracks.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(QDir().rmdir(ini));
    QVERIFY(QFile::rename(movedIni, ini));

    QVERIFY(tracks.setJoinSegments(0, true));
    QCOMPARE(tracks.visibleSegments().size(), 1);
    QCOMPARE(tracks.visibleSegments().first().points, (QList<QPointF>{{0, 0}, {0.001, 0}}));
    QCOMPARE(tracks.overview(0).value(QStringLiteral("duration")).toDouble(), 60);
    QVERIFY(tracks.overview(0).value(QStringLiteral("distance")).toDouble() > 111);
    QCOMPARE(tracks.intervals(0).value(QStringLiteral("rows")).toList().size(), 2);
    QCOMPARE(tracks.chart(0).value(QStringLiteral("elapsed")).toDouble(), 60);
    QCOMPARE(tracks.renameTrack(0, QStringLiteral("Kept")), QStringLiteral("Kept"));
    Tracks reopened(path);
    QCOMPARE(reopened.rowCount(), 1);
    QVERIFY(reopened.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(reopened.setJoinSegments(0, false));
    QVERIFY(Tracks(path).visibleSegments().isEmpty());
    QFile original(QDir(path).filePath(QStringLiteral("Kept.gpx")));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), gpx);
}

void TrackVisibilityFailureTest::removeTrackDuringFailedJoin()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("survey.gpx")));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/></trkseg>
        <trkseg><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QVERIFY(tracks.overview(0).value(QStringLiteral("canJoinSegments")).toBool());
    QVERIFY(tracks.setShown(0, false));
    QVERIFY(tracks.setShown(0, true));
    const auto ini = QDir(root).filePath(QStringLiteral("selection.ini"));
    QFile savedSettings(ini);
    QVERIFY(savedSettings.open(QIODevice::ReadOnly));
    const auto savedBytes = savedSettings.readAll();
    savedSettings.close();
    QVERIFY(QFile::rename(ini, ini + QStringLiteral(".parked")));
    QVERIFY(QDir().mkdir(ini));

    bool removed = false;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!removed && !tracks.error().isEmpty()) {
            removed = true;
            QVERIFY(tracks.removeTrackFile(QStringLiteral("survey.gpx")));
        }
    });
    QVERIFY(!tracks.setJoinSegments(0, true));
    QVERIFY(removed);
    QCOMPARE(tracks.rowCount(), 0);

    QVERIFY(QDir().rmdir(ini));
    QVERIFY(QFile::rename(ini + QStringLiteral(".parked"), ini));
    QFile restoredSettings(ini);
    QVERIFY(restoredSettings.open(QIODevice::ReadOnly));
    QCOMPARE(restoredSettings.readAll(), savedBytes);
    Tracks reopened(root);
    QCOMPARE(reopened.rowCount(), 0);
}

void MapViewTest::showsImportedTrack()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("rive.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <metadata><name>River route</name></metadata>
        <extensions><color>#ff30e0</color><width>medium</width></extensions>
        <wpt lat="56.92607" lon="24.159547"><name>Trailhead</name><desc>By the river</desc></wpt>
        <trk><trkseg><trkpt lat="56.92607" lon="24.159547"><ele>4</ele><time>2026-11-30T12:00:00Z</time></trkpt>
        <trkpt lat="56.92615" lon="24.1610"><ele>9</ele><time>2026-11-30T12:00:30Z</time></trkpt></trkseg>
        <trkseg><trkpt lat="56.92632" lon="24.1612"><time>2026-11-30T12:01:00Z</time></trkpt>
        <trkpt lat="56.92665" lon="24.1624"><time>2026-11-30T12:02:15Z</time></trkpt></trkseg></trk>
        <rte><rtept lat="56.925" lon="24.1600"/><rtept lat="56.924" lon="24.1616"/></rte>
        </gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.visibleSegments().size(), 2);
    QCOMPARE(tracks.visibleSegments().first().points.first(), QPointF(24.159547, 56.92607));
    QCOMPARE(tracks.visibleSegments().first().color, 0xffff30e0u);
    QCOMPARE(tracks.visibleSegments().first().width, QStringLiteral("medium"));
    QVERIFY(!tracks.setAppearance(0, QStringLiteral("#00842b"), QStringLiteral("25")));
    const QPointF approach(24.150, 56.92607);
    const QGeoPositionInfo approachFix({approach.y(), approach.x()}, QDateTime::currentDateTimeUtc());
    const auto wholeTrack = RouteProvider::followTrack({tracks.document(0)}, {}, QStringLiteral("bicycle"),
                                                       {approachFix, -1, true});
    QVERIFY2(wholeTrack.error.isEmpty(), qPrintable(wholeTrack.error));
    QCOMPARE(wholeTrack.points.size(), 5);
    QCOMPARE(wholeTrack.points.first(), approach);
    QCOMPARE(wholeTrack.points.last(), QPointF(24.1624, 56.92665));
    QCOMPARE(Tracks(path).visibleSegments().size(), 2);
    const auto overview = tracks.overview(0);
    QCOMPARE(overview.value(QStringLiteral("points")).toInt(), 4);
    QCOMPARE(overview.value(QStringLiteral("duration")).toDouble(), 105.0);
    QVERIFY(overview.value(QStringLiteral("hasElevation")).toBool());
    QCOMPARE(overview.value(QStringLiteral("minElevation")).toDouble(), 4.0);
    QCOMPARE(overview.value(QStringLiteral("maxElevation")).toDouble(), 9.0);
    const auto distance = overview.value(QStringLiteral("distance")).toDouble();
    QVERIFY(distance > 165 && distance < 175);
    const auto copy = QUrl::fromLocalFile(directory.filePath(QStringLiteral("exported.gpx")));
    QVERIFY(!tracks.exportGpx(QStringLiteral("../rive.gpx"), copy));
    QVERIFY(!tracks.exportGpx(QStringLiteral("rive.gpx"),
                              QUrl::fromLocalFile(QDir(path).filePath(QStringLiteral("rive.gpx")))));
    QVERIFY(tracks.exportGpx(QStringLiteral("rive.gpx"), copy));
    QFile exported(copy.toLocalFile());
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(exported.readAll(), gpx);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.1609, 56.92615}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff30e0));
    saveScreenshot(window, QStringLiteral("phone-track.png"));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#a71de1"), QStringLiteral("12")));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffa71de1));
    saveScreenshot(window, QStringLiteral("phone-track-purple.png"));
    QVERIFY(tracks.setAppearance(0, {}, {}));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff30e0));

    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackShown")));
    QVERIFY(layersReady(window));
    const auto *toggle = sceneItem(window->contentItem(), QStringLiteral("trackShown"));
    const auto position = sceneCenter(toggle);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(Tracks(path).visibleSegments().isEmpty());

    auto *entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    QVERIFY(entry);
    const auto entryPosition = entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, entryPosition, window);
    QTest::touchEvent(window, touch).release(0, entryPosition, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(layersReady(window));
    auto *join = sceneItem(window->contentItem(), QStringLiteral("joinTrackSegments"));
    QVERIFY(join && join->isVisible());
    QVERIFY(!join->property("checked").toBool());
    const auto joinPosition = sceneCenter(join);
    QTest::touchEvent(window, touch).press(0, joinPosition, window);
    QTest::touchEvent(window, touch).release(0, joinPosition, window);
    QTRY_VERIFY(join->property("checked").toBool());
    const auto joined = tracks.overview(0);
    QVERIFY(joined.value(QStringLiteral("distance")).toDouble() > distance + 20);
    QCOMPARE(joined.value(QStringLiteral("duration")).toDouble(), 135.0);
    QCOMPARE(tracks.chart(0).value(QStringLiteral("elapsed")).toDouble(), 135.0);
    QVERIFY(tracks.visibleSegments().isEmpty());
    tracks.setShown(0, true);
    QCOMPARE(tracks.visibleSegments().size(), 1);
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);
    tracks.setShown(0, false);
    auto *duration = sceneItem(window->contentItem(), QStringLiteral("trackDuration"));
    QTRY_COMPARE(duration->property("text").toString(), QStringLiteral("2 min 15 s"));
    QTRY_COMPARE(join->property("position").toDouble(), 1.0);
    saveScreenshot(window, QStringLiteral("phone-joined-track.png"));
    QTest::touchEvent(window, touch).press(0, joinPosition, window);
    QTest::touchEvent(window, touch).release(0, joinPosition, window);
    QTRY_VERIFY(!join->property("checked").toBool());
    QTRY_COMPARE(duration->property("text").toString(), QStringLiteral("1 min 45 s"));
    auto *waypoint = sceneItem(window->contentItem(), QStringLiteral("trackWaypoint"));
    QVERIFY(waypoint && waypoint->isVisible());
    QCOMPARE(waypoint->property("text").toString(), QStringLiteral("Trailhead"));
    QTest::touchEvent(window, touch).press(0, sceneCenter(waypoint), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(waypoint), window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.159547, 56.92607)).length() < 0.00001);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());

    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    QVERIFY(layersReady(window));
    auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(layersReady(window));

    auto *appearance = sceneItem(window->contentItem(), QStringLiteral("trackAppearance"));
    QVERIFY(appearance && appearance->isVisible());
    tap(sceneCenter(appearance));
    auto *trackColor = sceneItem(window->contentItem(), QStringLiteral("trackColor"));
    QVERIFY(trackColor);
    QTRY_VERIFY(trackColor->isVisible());
    QCOMPARE(trackColor->property("currentValue").toString(), QString());
    auto *trackWidth = sceneItem(window->contentItem(), QStringLiteral("trackWidth"));
    QVERIFY(trackWidth && trackWidth->isVisible());
    QVERIFY(trackColor->setProperty("currentIndex", 9));
    QVERIFY(trackWidth->setProperty("currentIndex", 4));
    auto *customWidth = sceneItem(window->contentItem(), QStringLiteral("customTrackWidth"));
    QTRY_VERIFY(customWidth && customWidth->isVisible());
    QVERIFY(customWidth->setProperty("value", 12));
    saveScreenshot(window, QStringLiteral("phone-track-appearance.png"));
    auto *applyAppearance = sceneItem(window->contentItem(), QStringLiteral("saveTrackAppearance"));
    QVERIFY(applyAppearance && applyAppearance->isVisible());
    const auto settings = QDir(path).filePath(QStringLiteral("selection.ini"));
    const auto parkedSettings = settings + QStringLiteral(".parked");
    QVERIFY(QFile::rename(settings, parkedSettings));
    QVERIFY(QDir().mkdir(settings));
    tap(sceneCenter(applyAppearance));
    auto *appearanceError = sceneItem(window->contentItem(), QStringLiteral("trackAppearanceError"));
    QTRY_VERIFY(appearanceError && appearanceError->isVisible());
    auto *accessibleAppearanceError = QAccessible::queryAccessibleInterface(appearanceError);
    QVERIFY(accessibleAppearanceError);
    QCOMPARE(accessibleAppearanceError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleAppearanceError->text(QAccessible::Name), tracks.error());
    QVERIFY(trackColor->isVisible());
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(parkedSettings, settings));
    tap(sceneCenter(applyAppearance));
    QTRY_VERIFY(!trackColor->isVisible());
    const auto stored = Tracks(path).appearance(0);
    QCOMPARE(stored.value(QStringLiteral("color")).toString(), QStringLiteral("#a71de1"));
    QCOMPARE(stored.value(QStringLiteral("width")).toString(), QStringLiteral("12"));

    auto *directions = sceneItem(window->contentItem(), QStringLiteral("trackDirections"));
    QVERIFY(directions && directions->isEnabled());
    tap(sceneCenter(directions));
    const auto selectedSegment = QStringLiteral("trackPathOption-1--1");
    QTRY_VERIFY(sceneItem(window->contentItem(), selectedSegment));
    tap(sceneCenter(sceneItem(window->contentItem(), selectedSegment)));
    auto *planner = map->routePlanner();
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->followingTrack());
    QVERIFY(!planner->canSaveTrack());
    const QList<QPointF> expectedPath{{24.1612, 56.92632}, {24.1624, 56.92665}};
    QCOMPARE(planner->points(), expectedPath);
    // A stale selection through the same map entry point as the track page
    // must not replace the route that is already prepared.
    QVERIFY(!map->followTrack(0, 999, -1));
    QVERIFY(!map->followTrack(999, -1, -1));
    QVERIFY(planner->followingTrack());
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-follow-track.png"));

    auto *startMode = sceneItem(window->contentItem(), QStringLiteral("trackStartMode"));
    QVERIFY(startMode && startMode->isVisible());
    QCOMPARE(startMode->property("currentIndex").toInt(), 1);
    tap(sceneCenter(startMode));
    const auto startOption = [&] { return sceneItem(window->contentItem(), QStringLiteral("trackStartOption-0")); };
    QTRY_VERIFY(startOption() && startOption()->isVisible());
    tap(sceneCenter(startOption()));
    QTRY_VERIFY(planner->trackFromBeginning());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    saveScreenshot(window, QStringLiteral("phone-follow-track-from-start.png"));

    auto *connectionMode = sceneItem(window->contentItem(), QStringLiteral("trackConnectionMode"));
    QVERIFY(connectionMode && connectionMode->isVisible());
    QCOMPARE(connectionMode->property("currentIndex").toInt(), 1);
    tap(sceneCenter(connectionMode));
    const auto straightOption = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("trackConnectionOption-0"));
    };
    QTRY_VERIFY(straightOption() && straightOption()->isVisible());
    tap(sceneCenter(straightOption()));
    QTRY_VERIFY(!planner->trackRouteConnections());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    saveScreenshot(window, QStringLiteral("phone-track-straight-connection.png"));

    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    QTRY_VERIFY(!startMode->isVisible());
    QTRY_VERIFY(!connectionMode->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-guidance-paused.png"));
    planner->stopGuidance();
    QTRY_VERIFY(startMode->isVisible());
    QTRY_VERIFY(connectionMode->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-guidance-stopped.png"));

    auto *reverse = sceneItem(window->contentItem(), QStringLiteral("reverseRoute"));
    QVERIFY(reverse && reverse->isVisible());
    tap(sceneCenter(reverse));
    QTRY_COMPARE(planner->points(), (QList<QPointF>{expectedPath.last(), expectedPath.first()}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearRoute"));
    QVERIFY(clear && clear->isVisible());
    revealControl(clear);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(clear));
    QTRY_COMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->followingTrack());

    tracks.setShown(0, false);

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    QVERIFY(layersReady(window));
    entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(layersReady(window));

    QVERIFY(tracks.renameTrack(0, QStringLiteral("../escape")).isEmpty());
    QFile occupied(QDir(path).filePath(QStringLiteral("Kept.gpx")));
    QVERIFY(occupied.open(QIODevice::WriteOnly));
    occupied.close();
    QVERIFY(tracks.renameTrack(0, QStringLiteral("Kept")).isEmpty());
    QVERIFY(occupied.remove());
    const auto unrelatedError = tracks.error();
    QVERIFY(!unrelatedError.isEmpty());

    auto *rename = window->findChild<QObject *>(QStringLiteral("renameTrackAction"));
    QVERIFY(rename && QMetaObject::invokeMethod(rename, "trigger"));
    auto *name = sceneItem(window->contentItem(), QStringLiteral("newTrackName"));
    QVERIFY(name);
    QTRY_VERIFY(name->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("rive"));
    auto *renameError = sceneItem(window->contentItem(), QStringLiteral("renameTrackError"));
    QVERIFY(renameError && !renameError->isVisible());
    QCOMPARE(tracks.error(), unrelatedError);
    auto *renameButton = sceneItem(window->contentItem(), QStringLiteral("confirmTrackRename"));
    QVERIFY(renameButton);
    QVERIFY(name->setProperty("text", QStringLiteral("../escape")));
    tap(sceneCenter(renameButton));
    QTRY_VERIFY(renameError && renameError->isVisible());
    auto *accessibleRenameError = QAccessible::queryAccessibleInterface(renameError);
    QVERIFY(accessibleRenameError);
    QCOMPARE(accessibleRenameError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleRenameError->text(QAccessible::Name), QStringLiteral("Enter a valid track name."));
    QCOMPARE(tracks.error(), unrelatedError);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!name->isVisible());
    QCOMPARE(tracks.error(), unrelatedError);
    QVERIFY(QMetaObject::invokeMethod(rename, "trigger"));
    QTRY_VERIFY(name->isVisible());
    QVERIFY(!renameError->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("rive"));
    QVERIFY(name->setProperty("text", QStringLiteral("River walk")));
    tap(sceneCenter(renameButton));
    const auto renamedPath = QDir(path).filePath(QStringLiteral("River walk.gpx"));
    QTRY_VERIFY(QFile::exists(renamedPath));
    QTRY_VERIFY(!name->isVisible());
    QCOMPARE(tracks.error(), unrelatedError);
    QVERIFY(!QFile::exists(QDir(path).filePath(QStringLiteral("rive.gpx"))));
    QFile renamed(renamedPath);
    QVERIFY(renamed.open(QIODevice::ReadOnly));
    QCOMPARE(renamed.readAll(), gpx);
    renamed.close();
    QVERIFY(Tracks(path).visibleSegments().isEmpty());
    QCOMPARE(Tracks(path).appearance(0), stored);

    QVERIFY(tracks.createFolder(QString(), QStringLiteral("Trips")));
    auto *changeFolder = window->findChild<QObject *>(QStringLiteral("changeTrackFolderAction"));
    QVERIFY(changeFolder && QMetaObject::invokeMethod(changeFolder, "trigger"));
    auto *destination = sceneItem(window->contentItem(), QStringLiteral("overviewTrackDestination"));
    QVERIFY(destination);
    QTRY_VERIFY(destination->isVisible());
    QCOMPARE(destination->property("currentIndex").toInt(), 0);
    QVERIFY(destination->setProperty("currentIndex", 1));
    auto *moveButton = sceneItem(window->contentItem(), QStringLiteral("confirmOverviewTrackMove"));
    QVERIFY(moveButton);
    const auto parkedMovePath = renamedPath + QStringLiteral(".parked");
    QVERIFY(QFile::rename(renamedPath, parkedMovePath));
    tap(sceneCenter(moveButton));
    auto *moveError = sceneItem(window->contentItem(), QStringLiteral("overviewTrackMoveError"));
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(QFile::rename(parkedMovePath, renamedPath));
    QFile conflict(QDir(path).filePath(QStringLiteral("Trips/River walk.gpx")));
    QVERIFY(conflict.open(QIODevice::WriteOnly));
    QCOMPARE(conflict.write("existing"), qint64(8));
    conflict.close();
    tap(sceneCenter(moveButton));
    auto *cancelConflict = sceneItem(window->contentItem(), QStringLiteral("cancelOverviewTrackConflict"));
    QTRY_VERIFY(cancelConflict && cancelConflict->isVisible());
    tap(sceneCenter(cancelConflict));
    QTRY_VERIFY(!destination->isVisible());
    QVERIFY(QFile::exists(renamedPath));
    QVERIFY(conflict.open(QIODevice::ReadOnly));
    QCOMPARE(conflict.readAll(), QByteArray("existing"));
    conflict.close();
    QVERIFY(QMetaObject::invokeMethod(changeFolder, "trigger"));
    QTRY_VERIFY(destination->isVisible());
    QVERIFY(destination->setProperty("currentIndex", 1));
    tap(sceneCenter(moveButton));
    auto *keepBoth = sceneItem(window->contentItem(), QStringLiteral("duplicateOverviewTrackMove"));
    QTRY_VERIFY(keepBoth && keepBoth->isVisible());
    saveScreenshot(window, QStringLiteral("phone-overview-track-move-conflict.png"));
    tap(sceneCenter(keepBoth));
    const auto movedPath = QDir(path).filePath(QStringLiteral("Trips/River walk (2).gpx"));
    QTRY_VERIFY(QFile::exists(movedPath));
    QTRY_VERIFY(!destination->isVisible());
    QVERIFY(!QFile::exists(renamedPath));
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/River walk (2).gpx"));
    QVERIFY(conflict.open(QIODevice::ReadOnly));
    QCOMPARE(conflict.readAll(), QByteArray("existing"));
    conflict.close();
    QCOMPARE(Tracks(path).appearance(0), stored);

    tracks.setShown(0, true);
    QCOMPARE(tracks.visibleSegments().size(), 2);
    QCOMPARE(tracks.visibleSegments().first().color, 0xffa71de1u);
    QCOMPARE(tracks.visibleSegments().first().width, QStringLiteral("12"));
    auto *remove = window->findChild<QObject *>(QStringLiteral("deleteTrackAction"));
    QVERIFY(remove && QMetaObject::invokeMethod(remove, "trigger"));
    auto *removeButton = sceneItem(window->contentItem(), QStringLiteral("confirmTrackDelete"));
    QVERIFY(removeButton);
    QTRY_VERIFY(removeButton->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    const auto parkedPath = movedPath + QStringLiteral(".parked");
    QVERIFY(QFile::rename(movedPath, parkedPath));
    tap(sceneCenter(removeButton));
    auto *deleteError = sceneItem(window->contentItem(), QStringLiteral("deleteTrackError"));
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(QFile::rename(parkedPath, movedPath));
    tap(sceneCenter(removeButton));
    QTRY_COMPARE(tracks.rowCount(), 0);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(!QFile::exists(movedPath));
    QVERIFY(tracks.visibleSegments().isEmpty());
    QCOMPARE(Tracks(path).rowCount(), 0);
}
