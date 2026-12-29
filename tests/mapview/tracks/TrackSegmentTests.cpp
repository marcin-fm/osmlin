#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "tracks/Tracks.h"

#include <cmath>
#include <QAccessible>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
const QString name = QStringLiteral("Segments.gpx");
const QByteArray fixture = R"(<g:gpx xmlns:g="http://www.topografix.com/GPX/1/1" xmlns:x="urn:extra" version="1.1">
<g:trk><g:trkseg><g:trkpt lat="56.9" lon="24.1"/><g:trkpt lat="56.91" lon="24.11"/></g:trkseg>
<g:trkseg><g:trkpt lat="57" lon="24.2"/><g:trkpt lat="57.01" lon="24.21"/><g:extensions><x:keep x:attr="yes"><![CDATA[a < b]]></x:keep></g:extensions></g:trkseg></g:trk>
</g:gpx>)";
bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}
QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
QVariantList choices(const Tracks &tracks)
{
    return tracks.overview(tracks.rowForFile(name)).value(QStringLiteral("segmentChoices")).toList();
}
}

void MapViewTest::reportsGpsTrackForImportedRawTrackOnly_data()
{
    QTest::addColumn<QByteArray>("gpx");
    QTest::addColumn<bool>("expected");
    QTest::addColumn<bool>("enabled");
    QTest::newRow("single-track-point")
        << QByteArray(R"(<gpx><trk><trkseg><trkpt lat="56" lon="24"/></trkseg></trk></gpx>)") << true << true;
    QTest::newRow("route-only")
        << QByteArray(R"(<gpx><rte><rtept lat="56" lon="24"/><rtept lat="57" lon="25"/></rte></gpx>)") << false << true;
    QTest::newRow("waypoint-only")
        << QByteArray(R"(<gpx><wpt lat="56" lon="24"/></gpx>)") << false << false;
    QTest::newRow("empty-track-with-waypoint")
        << QByteArray(R"(<gpx><wpt lat="56" lon="24"/><trk><trkseg/></trk></gpx>)") << false << false;
    QTest::newRow("single-route-point-with-waypoint")
        << QByteArray(R"(<gpx><wpt lat="56" lon="24"/><rte><rtept lat="56" lon="24"/></rte></gpx>)") << false << true;
}

void MapViewTest::reportsGpsTrackForImportedRawTrackOnly()
{
    QFETCH(QByteArray, gpx);
    QFETCH(bool, expected);
    QFETCH(bool, enabled);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(name);
    QVERIFY(writeFile(source, gpx));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY2(tracks.importGpx(QUrl::fromLocalFile(source)), qPrintable(tracks.error()));
    const int row = tracks.rowForFile(name);
    QVERIFY(row >= 0);
    QCOMPARE(tracks.overview(row).value(QStringLiteral("hasGpsTrack")), QVariant(expected));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    waitForLayers(window);
    auto *entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    auto *touch = QTest::createTouchDevice();
    const auto position = entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    QVERIFY(overview->setProperty("mapAvailable", true));
    auto *edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit);
    QTRY_COMPARE(edit->property("enabled").toBool(), enabled);
    if (!enabled && gpx.contains("<wpt ")) {
        auto *groupEdit = sceneItem(window->contentItem(), QStringLiteral("editWaypointGroup"));
        QVERIFY(groupEdit && groupEdit->isEnabled());
        const auto groupPosition = sceneCenter(groupEdit);
        QTest::touchEvent(window, touch).press(0, groupPosition, window);
        QTest::touchEvent(window, touch).release(0, groupPosition, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("waypointGroupName"))
                    && sceneItem(window->contentItem(), QStringLiteral("waypointGroupName"))->isVisible());
    }
}

void MapViewTest::deletesSavedTrackSegments()
{
    QTemporaryDir directory;
    const auto path = directory.filePath(name);
    QVERIFY(writeFile(path, fixture));
    Tracks tracks(directory.path());
    QCOMPARE(choices(tracks).size(), 2);
    const auto first = choices(tracks).first().toMap();
    const auto second = choices(tracks).last().toMap();
    QSignalSpy changed(&tracks, &Tracks::visibilityChanged);
    QVERIFY(tracks.removeSegment(name, first));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(tracks.visibleSegments().size(), 1);
    const auto saved = readFile(path);
    QVERIFY(saved.contains("x:attr=\"yes\""));
    QVERIFY(saved.contains("<![CDATA[a < b]]>"));
    QVERIFY(!tracks.removeSegment(name, second));
    QCOMPARE(readFile(path), saved);
    QVERIFY(!tracks.removeSegment(name, choices(tracks).first().toMap()));
    QCOMPARE(readFile(path), saved);
    Tracks reopened(directory.path());
    QCOMPARE(choices(reopened).size(), 1);
}

void MapViewTest::ignoresMalformedGpxNumericPointsAndKeepsBoundaries()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpx = QByteArray(R"(<gpx version="1.1"><trk>
        <trkseg>
            <trkpt lat="56" lon="24"><time>2024-01-01T00:00:00Z</time><ele>10</ele></trkpt>
            <trkpt lat="56.001" lon="24"><time>2024-01-01T00:01:00Z</time><ele>not-a-number</ele></trkpt>
            <trkpt lat="91" lon="24"><time>not-a-time</time><ele>20</ele></trkpt>
            <trkpt lat="56.003" lon="24"><time>2024-01-01T00:03:00Z</time><ele>30</ele></trkpt>
            <trkpt lat="56.004" lon="181"><time>2024-01-01T00:04:00Z</time></trkpt>
            <trkpt lat="56.005" lon="24"><time>2024-01-01T00:05:00Z</time><ele>40</ele></trkpt>
            <trkpt lat="56.006" lon="24"><time>2024-01-01T00:04:00Z</time><ele>Infinity</ele></trkpt>
        </trkseg>
        <trkseg>
            <trkpt lat="57" lon="25"><time>2024-01-01T00:06:00Z</time></trkpt>
            <trkpt lat="57.001" lon="25"><time>2024-01-01T00:07:00Z</time></trkpt>
        </trkseg>
    </trk></gpx>)");
    const auto path = directory.filePath(QStringLiteral("Malformed.gpx"));
    QVERIFY(writeFile(path, gpx));

    Tracks tracks(directory.path());
    const int row = tracks.rowForFile(QStringLiteral("Malformed.gpx"));
    QVERIFY(row >= 0);
    const auto overview = tracks.overview(row);
    QCOMPARE(overview.value(QStringLiteral("points")).toInt(), 7);
    QCOMPARE(overview.value(QStringLiteral("duration")).toDouble(), 180.0);
    QCOMPARE(overview.value(QStringLiteral("hasElevation")).toBool(), true);

    QVERIFY(tracks.setShown(row, true));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 3);
    QCOMPARE(segments.at(0).points.size(), 2);
    QCOMPARE(segments.at(1).points.size(), 2);
    QCOMPARE(segments.at(2).points.size(), 2);
    QCOMPARE(segments.at(0).points.first(), QPointF(24, 56));
    QCOMPARE(segments.at(0).points.last(), QPointF(24, 56.001));
    QCOMPARE(segments.at(1).points.first(), QPointF(24, 56.005));
    QCOMPARE(segments.at(1).points.last(), QPointF(24, 56.006));
    QCOMPARE(segments.at(2).points.first(), QPointF(25, 57));
    QCOMPARE(segments.at(2).points.last(), QPointF(25, 57.001));
    QCOMPARE(segments.at(0).elevations.first(), 10.0);
    QVERIFY(std::isnan(segments.at(0).elevations.last()));
    QCOMPARE(segments.at(1).elevations.first(), 40.0);
    QVERIFY(std::isnan(segments.at(1).elevations.last()));
    QCOMPARE(segments.at(2).elevations.size(), 2);
}

void MapViewTest::deletesTrackSegmentWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(writeFile(directory.filePath(name), fixture));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto *entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    const auto entryPosition = entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, entryPosition, window);
    QTest::touchEvent(window, touch).release(0, entryPosition, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    auto *analyze = sceneItem(window->contentItem(), QStringLiteral("analyzeTrackSegment-0"));
    QVERIFY(analyze && analyze->isVisible());
    const auto analyzePosition = sceneCenter(analyze);
    QTest::touchEvent(window, touch).press(0, analyzePosition, window);
    QTest::touchEvent(window, touch).release(0, analyzePosition, window);
    auto *analysisError = sceneItem(window->contentItem(), QStringLiteral("trackSegmentAnalysisError"));
    QTRY_VERIFY(analysisError && analysisError->isVisible());
    auto *accessibleAnalysisError = QAccessible::queryAccessibleInterface(analysisError);
    QVERIFY(accessibleAnalysisError);
    QCOMPARE(accessibleAnalysisError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleAnalysisError->text(QAccessible::Name),
             QStringLiteral("This segment has no elevation or speed data to chart."));
    QCOMPARE(choices(tracks).size(), 2);
    auto *button = sceneItem(window->contentItem(), QStringLiteral("deleteTrackSegment-0"));
    QVERIFY(button && button->isVisible());
    const auto position = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("deleteSegmentDialog"));
    QTRY_VERIFY(dialog && dialog->property("visible").toBool());
    auto *confirm = sceneItem(window->contentItem(), QStringLiteral("confirmDeleteTrackSegment"));
    QVERIFY(confirm && confirm->isVisible());
    const auto confirmPosition = sceneCenter(confirm);
    QTest::touchEvent(window, touch).press(0, confirmPosition, window);
    QTest::touchEvent(window, touch).release(0, confirmPosition, window);
    QTRY_COMPARE(choices(tracks).size(), 1);
}
