#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "places/MapMarkers.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"
#include "tracks/TrackWaypoints.h"
#include "offline-maps/MapDownloads.h"
#include "places/LinkedGpxArchive.h"

#include <QAccessible>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

namespace {
const auto trackName = QStringLiteral("River.gpx");
const QByteArray source = R"(<g:gpx version="1.1" xmlns:g="http://www.topografix.com/GPX/1/1" xmlns:extra="urn:tests">
    <g:metadata><g:name>River</g:name></g:metadata>
    <g:wpt lat="56.926" lon="24.159">
        <g:name>Bridge</g:name><g:cmt>Old comment</g:cmt><g:type>Walk</g:type>
        <g:extensions><extra:sample extra:kind="example"><![CDATA[A < B]]></extra:sample>
          <color extra:source="original">#ff336699</color></g:extensions>
    </g:wpt>
    <g:trk><g:trkseg><g:trkpt lat="56.926" lon="24.159"/><g:trkpt lat="56.927" lon="24.16"/>
        <g:extensions><extra:data>keep</extra:data></g:extensions>
    </g:trkseg></g:trk>
</g:gpx>)";

bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

int waypointColorPixelCount(const QImage &image)
{
    constexpr QRgb waypointColor = 0xff336699;
    const int radius = qRound(48 * image.devicePixelRatio());
    const QRect area = QRect(image.width() / 2 - radius, image.height() / 2 - radius,
                             2 * radius, 2 * radius).intersected(image.rect());
    int pixels = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor color(image.pixel(x, y));
            if (qAbs(color.red() - qRed(waypointColor)) < 12
                && qAbs(color.green() - qGreen(waypointColor)) < 12
                && qAbs(color.blue() - qBlue(waypointColor)) < 12)
                ++pixels;
        }
    }
    return pixels;
}

struct WaypointWindow
{
    MapLocation location{new TestPositionSource};
    TrackRecorder recorder;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    WaypointWindow(Tracks &tracks, const QString &directory)
        : recorder(tracks, location, QDir(directory).filePath(QStringLiteral("recording.sqlite")))
    {
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                     {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    }

    void open()
    {
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        window->showMaximized();
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        map = window->findChild<MapView *>();
        QVERIFY(map);
    }

    void restore(const QPointF &bridge)
    {
        map->restoreMaps({testMap()}, bridge, 16);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_COMPARE(map->zoom(), 16);
    }
};

}

static void checkSavedPinActions(QQuickWindow *window, QPointingDevice *touch, QQuickItem *panel)
{
    QTRY_VERIFY(panel && panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("Bridge"));
    QCOMPARE(panel->property("waypointFile").toString(), trackName);
    QCOMPARE(panel->property("trackWaypoint").toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Bridge"));
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    QCOMPARE(edit->property("text").toString(), QStringLiteral("Edit waypoint"));
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));
}

template<typename Tap>
static void editDraftPin(QQuickWindow *window, QPointingDevice *touch, QQuickItem *panel,
                         TrackRecorder &recorder, const Tap &tap)
{
    QTRY_VERIFY(panel->isVisible());
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    window->grabWindow();
    edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    tap(sceneCenter(edit));
    auto *name = sceneItem(window->contentItem(), QStringLiteral("trackWaypointName"));
    QTRY_VERIFY(name && name->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("Draft bridge"));
    saveScreenshot(window, QStringLiteral("phone-edit-waypoint-pin.png"));
    tap(sceneCenter(name));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("edited bridge"))
        QTest::keyClick(window, key);
    auto *category = sceneItem(window->contentItem(), QStringLiteral("trackWaypointCategory"));
    QVERIFY(category && category->isVisible());
    revealControl(category);
    tap(sceneCenter(category));
    for (const char key : QByteArray("hike"))
        QTest::keyClick(window, key);
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveTrackWaypoint"));
    QVERIFY(save && save->isVisible());
    auto *color = sceneItem(window->contentItem(), QStringLiteral("trackWaypointColor"));
    QVERIFY(color);
    QVERIFY(color->setProperty("text", QStringLiteral("invalid-color")));
    tap(sceneCenter(save));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("trackWaypointError"));
    QTRY_VERIFY(error && error->isVisible());
    QVERIFY(panel->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), recorder.error());
    QVERIFY(color->setProperty("text", QString()));
    tap(sceneCenter(save));
    QTRY_COMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("edited bridge"));
    QTRY_VERIFY(!panel->isVisible());
}

void MapViewTest::selectsTrackWaypointPinsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFixture(directory.filePath(trackName), source));
    const auto hiddenTrack = QStringLiteral("Hidden.gpx");
    const auto hiddenSource = QByteArray(source).replace("</g:gpx>",
        "<g:extensions><points_groups><group name=\"Walk\" hidden=\"true\"/></points_groups></g:extensions></g:gpx>");
    QVERIFY(writeFixture(directory.filePath(hiddenTrack), hiddenSource));
    Tracks tracks(directory.path());
    const QPointF bridge(24.159, 56.926);
    QVERIFY(tracks.setShown(tracks.rowForFile(trackName), true));
    QVERIFY(tracks.setShown(tracks.rowForFile(hiddenTrack), true));
    QCOMPARE(tracks.visibleWaypointPins().size(), 1);
    QCOMPARE(tracks.visibleWaypointPins().first().location, bridge);

    WaypointWindow fixture(tracks, directory.path());
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    auto &recorder = fixture.recorder;
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    fixture.restore(bridge);
    if (QTest::currentTestFailed())
        return;
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markers.add(QStringLiteral("Waypoint duplicate"), bridge + QPointF(0.000005, 0)));
    map->setMarkers(&markers);
    QTest::qWait(1000);
    window->grabWindow();
    const QPoint center = sceneCenter(map);
    QSignalSpy selected(map, &MapView::trackWaypointSelected);
    QSignalSpy chooser(map, &MapView::multiplePoisSelected);
    tap(center);
    QTRY_COMPARE(selected.size(), 1);
    QVERIFY(chooser.isEmpty());
    QCOMPARE(selected.first().at(0).toString(), trackName);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Bridge"));

    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    checkSavedPinActions(window, touch, panel);
    if (QTest::currentTestFailed())
        return;
    map->setMarkers(nullptr);
    QVERIFY(tracks.setShown(tracks.rowForFile(trackName), false));
    QVERIFY(tracks.visibleWaypointPins().isEmpty());
    recorder.start();
    QVERIFY(recorder.addWaypoint(bridge, QStringLiteral("Draft bridge"), {}, {}));
    window->grabWindow();
    tap(center);
    QTRY_COMPARE(selected.size(), 2);
    QVERIFY(selected.last().at(0).toString().isEmpty());
    QCOMPARE(selected.last().at(1).toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Draft bridge"));
    editDraftPin(window, touch, panel, recorder, tap);
}

void MapViewTest::hidesAndRestoresTrackWaypointInRenderedFrame()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFixture(directory.filePath(trackName), source));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile(trackName);
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));

    WaypointWindow fixture(tracks, directory.path());
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    const QPointF bridge(24.159, 56.926);
    fixture.restore(bridge);
    if (QTest::currentTestFailed())
        return;

    const auto waypointRendered = [window](bool visible) {
        const QImage frame = mapImage(window);
        return hasMapDetail(frame) && (waypointColorPixelCount(frame) >= 10) == visible;
    };
    window->update();
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(true), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-visible.png"));

    QVERIFY(tracks.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), false));
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(false), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-hidden.png"));

    QVERIFY(tracks.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), true));
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(true), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-restored.png"));
}
