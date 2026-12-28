#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <algorithm>

using namespace MapViewTestSupport;

void MapViewTest::preservesNativeLaneDirectionsInGpx_data()
{
    QTest::addColumn<QUrl>("map");
    QTest::addColumn<QPointF>("start");
    QTest::addColumn<QPointF>("end");
    QTest::addColumn<QString>("profile");
    QTest::addColumn<QString>("expectedTurn");

    const QDir fixtures(QStringLiteral(OSMLIN_LANE_FIXTURES));
    QFile corpus(fixtures.filePath(QStringLiteral("../test_turn_lanes.json")));
    QVERIFY2(corpus.open(QIODevice::ReadOnly), qPrintable(corpus.errorString()));
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(corpus.readAll(), &error);
    QVERIFY2(document.isArray(), qPrintable(error.errorString()));
    const auto cases = document.array();
    const auto entry = std::find_if(cases.cbegin(), cases.cend(), [](const QJsonValue &value) {
        return value.toObject().value(QStringLiteral("testName")).toString()
            == QStringLiteral("106. Frankfurter Straße Wiesbaden");
    });
    QVERIFY2(entry != cases.cend(), "Wiesbaden case missing from the pinned lane corpus");
    const auto test = (*entry).toObject();
    const auto params = test.value(QStringLiteral("params")).toObject();
    QVERIFY(!params.contains(QStringLiteral("ignore")));
    QVERIFY(!params.contains(QStringLiteral("ignoreNative")));
    const auto mapPath = fixtures.filePath(params.value(QStringLiteral("map")).toString());
    QVERIFY2(QFileInfo(mapPath).isFile(), qPrintable(mapPath));
    const auto coordinate = [&](const QString &field) {
        const auto point = test.value(field).toObject();
        return QGeoCoordinate(point.value(QStringLiteral("latitude")).toDouble(qQNaN()),
                              point.value(QStringLiteral("longitude")).toDouble(qQNaN()));
    };
    const auto start = coordinate(QStringLiteral("startPoint"));
    const auto end = coordinate(QStringLiteral("endPoint"));
    QVERIFY(start.isValid());
    QVERIFY(end.isValid());
    const QUrlQuery query(QUrl(test.value(QStringLiteral("url")).toString()));
    const auto profile = query.queryItemValue(QStringLiteral("profile"));
    QCOMPARE(profile, QStringLiteral("car"));
    const auto expected = test.value(QStringLiteral("expectedResults")).toObject()
        .value(QStringLiteral("39971314")).toString();
    QVERIFY(!expected.isEmpty());
    QTest::newRow("wiesbaden-106") << QUrl::fromLocalFile(mapPath)
        << QPointF(start.longitude(), start.latitude()) << QPointF(end.longitude(), end.latitude())
        << profile << expected;
}

void MapViewTest::preservesNativeLaneDirectionsInGpx()
{
    QFETCH(QUrl, map);
    QFETCH(QPointF, start);
    QFETCH(QPointF, end);
    QFETCH(QString, profile);
    QFETCH(QString, expectedTurn);
    const auto route = RouteProvider::calculate({map}, start, end, profile);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));

    // The exported guidance exposes the complete turn signature, but not the Java test's road ID.
    const auto verifyLanes = [&](const RouteProvider::Route &candidate) {
        QStringList signatures;
        for (const auto &step : candidate.steps) {
            if (step.lanes.isEmpty())
                continue;
            QStringList lanes;
            for (const auto &lane : step.lanes) {
                const auto turns = lane.turns.join(QLatin1Char(','));
                lanes.append(lane.recommended ? QLatin1Char('+') + turns : turns);
            }
            const auto signature = step.turn + QLatin1Char(':') + lanes.join(QLatin1Char('|'));
            signatures.append(step.skipSpeech ? QStringLiteral("[MUTE] ") + signature : signature);
        }
        QCOMPARE_EQ(signatures.count(expectedTurn), 1);
    };
    verifyLanes(route);
    QVERIFY(route.gpx);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("wiesbaden.gpx"));
    QVERIFY(route.gpx->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    const auto restored = RouteProvider::followTrack({document}, {}, profile);
    QVERIFY2(restored.error.isEmpty(), qPrintable(restored.error));
    verifyLanes(restored);
}

static void writeSilentLaneRoute(QFile &file)
{
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/>
        <trkpt lat="0" lon="0.01"/><trkpt lat="0" lon="0.02"/><trkpt lat="0.02" lon="0.02"/>
        <extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="3" segmentTime="60"
            turnType="C" skipTurn="true" turnLanes="+C,TL,KR|+C|TR|TR"/>
        <osmand:segment startTrkptIdx="3" length="2" segmentTime="60" turnType="TL"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(file.write(gpx), gpx.size());
    file.close();
}

static void openLaneGuidance(QQmlApplicationEngine &engine, MapLocation &location,
                             QQuickWindow *&window, MapView *&map)
{
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    map = window->findChild<MapView *>();
    QVERIFY(map);
}

void MapViewTest::showsSilentTurnLanesDuringGuidance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("lanes.gpx")));
    writeSilentLaneRoute(file);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(file.fileName())));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    openLaneGuidance(engine, location, window, map);
    if (QTest::currentTestFailed())
        return;
    auto *planner = map->routePlanner();
    QVERIFY(planner->followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(QTest::qWaitForWindowActive(window));
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    auto *guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance && guidance->isVisible());
    window->contentItem()->polish();
    QVERIFY(!window->grabWindow().isNull());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(guidance);
    QVERIFY(window->geometry().size().isValid());
    QVERIFY(QRect(QPoint(), window->size()).contains(position));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(planner->guiding());

    const auto lanes = [window] { return sceneItem(window->contentItem(), QStringLiteral("navigationLanes")); };
    QVERIFY(lanes());
    source->report({0.002, 0}, 1, 10, 90);
    QTRY_COMPARE(planner->navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    QVERIFY(!lanes()->isVisible());
    source->report({0.004, 0}, 2, 10, 90);
    QTRY_VERIFY(lanes()->isVisible());
    const auto directions = planner->navigation().value(QStringLiteral("lanes")).toList();
    QCOMPARE(directions.size(), 4);
    QCOMPARE(directions.first().toMap().value(QStringLiteral("turns")).toStringList(),
             QStringList({QStringLiteral("C"), QStringLiteral("TL"), QStringLiteral("KR")}));
    auto *firstLane = sceneItem(window->contentItem(), QStringLiteral("navigationLane-0"));
    QVERIFY(firstLane);
    const auto *accessibleLane = QAccessible::queryAccessibleInterface(firstLane);
    QVERIFY(accessibleLane);
    QCOMPARE(accessibleLane->text(QAccessible::Name), QStringLiteral("Recommended lane 1"));
    QCOMPARE(accessibleLane->text(QAccessible::Description), QStringLiteral("Go ahead, Turn left, Keep right"));
    QCOMPARE(planner->navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    saveScreenshot(window, QStringLiteral("phone-lane-guidance.png"));
    source->report({0.012, 0}, 3, 10, 90);
    QTRY_VERIFY(!lanes()->isVisible());
    QVERIFY(!planner->navigation().contains(QStringLiteral("lanes")));
}
