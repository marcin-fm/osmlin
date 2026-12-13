#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/RecordingSplit.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::excludesCachedFixAfterServiceLoss()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QGeoPositionInfo cached(QGeoCoordinate(56.92, 24.15), QDateTime::currentDateTimeUtc().addSecs(-600));
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        QCOMPARE(source->starts, 1);
        QCOMPARE(recorder.pointCount(), 0);
        emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        source->cached = cached;
        recorder.start();
        QCOMPARE(source->starts, 2);
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        QCOMPARE(location.fix(), cached);
        QCOMPARE(recorder.pointCount(), 0);
        QVERIFY(recorder.recordedPositions().isEmpty());
        QVERIFY(recorder.visibleSegments().isEmpty());

        // A callback carries no indication of whether its fix came from a cache.
        emit source->positionUpdated(cached);
        QCOMPARE(recorder.pointCount(), 1);
        QCOMPARE(recorder.recordedPositions().first(), cached);
        QVERIFY(recorder.visibleSegments().isEmpty()); // A single point is not a line.
        emit source->positionUpdated(cached);
        QCOMPARE(recorder.pointCount(), 1);
    }
    MapLocation reopenedLocation(new TestPositionSource);
    TrackRecorder reopened(tracks, reopenedLocation, database);
    QCOMPARE(reopened.state(), TrackRecorder::Paused);
    QCOMPARE(reopened.pointCount(), 1);
    QCOMPARE(reopened.recordedPositions().first(), cached);
    QVERIFY(reopened.visibleSegments().isEmpty());
}

void MapViewTest::recordsStaleProviderCallbacks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    const auto now = QDateTime::currentDateTimeUtc();
    source->cached = QGeoPositionInfo(QGeoCoordinate(56.92, 24.15), now);
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("draft.sqlite")));
    QVERIFY(recorder.setOptions(0, 0, 0, 0));
    recorder.start();
    QCOMPARE(recorder.pointCount(), 0); // Explicit last-known lookup is display only.
    QCOMPARE(location.fix(), source->cached);
    const QSignalSpy processed(&location, &MapLocation::deviceFixProcessed);
    const QGeoPositionInfo future(QGeoCoordinate(56.95, 24.18), now.addDays(1));
    emit source->positionUpdated(future);
    QCOMPARE(recorder.pointCount(), 0);

    QGeoPositionInfo fix(QGeoCoordinate(56.93, 24.16), now.addSecs(-3600));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 1);
    QCOMPARE(recorder.recordedPositions().first(), fix);
    QCOMPARE(location.fix(), source->cached); // Recording does not rewind the map.
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 1);
    fix.setCoordinate(QGeoCoordinate(56.94, 24.17));
    emit source->positionUpdated(fix); // Duplicate timestamp, different coordinates.
    QCOMPARE(recorder.pointCount(), 1);
    fix.setTimestamp(now.addSecs(-3601));
    emit source->positionUpdated(fix); // An older callback cannot rewind the recording.
    QCOMPARE(recorder.pointCount(), 1);
    fix.setTimestamp(now.addSecs(-3599));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 2);
    fix.setTimestamp(now.addSecs(3600));
    emit source->positionUpdated(fix); // Future outlier must not poison recording order.
    QCOMPARE(recorder.pointCount(), 2);
    fix.setTimestamp(now.addSecs(-3598));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    QVERIFY(processed.isEmpty()); // Neither stale fixes nor outliers reach live monitoring.

    location.beginSimulation(MapLocation::SimulationSource::Navigation);
    fix.setTimestamp(now.addSecs(-3597));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.setSimulatedFix(fix); // Navigation simulation is display-only.
    QCOMPARE(location.fix(), fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.endSimulation();
    location.prepareForSleep(true);
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.prepareForSleep(false);
    emit source->positionUpdated(fix); // Wake requires a newer device fix.
    QCOMPARE(recorder.pointCount(), 3);
    fix.setTimestamp(now.addSecs(1));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 4);
    QCOMPARE(processed.size(), 1);

    location.clearLostFix();
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(fix); // Lost-fix recovery rejects the last device timestamp.
    QCOMPARE(recorder.pointCount(), 4);
    fix.setTimestamp(now.addSecs(2));
    emit source->positionUpdated(fix); // A newer provider callback resumes recording.
    QCOMPARE(recorder.pointCount(), 5);
    QCOMPARE(recorder.recordedPositions().last(), fix);
    QCOMPARE(processed.size(), 2);
}

void MapViewTest::rebindsRecorderToLiveProviderAfterTeardown()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const auto now = QDateTime::currentDateTimeUtc();

    {
        TrackRecorder recorder(tracks, location, database);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        emit source->positionUpdated(
            QGeoPositionInfo(QGeoCoordinate(56.93, 24.16), now));
        QCOMPARE(recorder.pointCount(), 1);
    }

    // The provider and MapLocation outlive the recorder. Its signal connection
    // must be gone until a replacement recorder binds to the same live source.
    const QGeoPositionInfo duringGap(QGeoCoordinate(56.94, 24.17), now.addSecs(1));
    emit source->positionUpdated(duringGap);

    {
        TrackRecorder recorder(tracks, location, database);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 1);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        const QGeoPositionInfo rebound(QGeoCoordinate(56.95, 24.18), now.addSecs(2));
        emit source->positionUpdated(rebound);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.recordedPositions().last(), rebound);
    }
}

void MapViewTest::filtersRecordingMotionThreshold()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("trip.ini"));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QPointF point(24.159547, 56.92607);
    QDateTime epoch;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        auto *source = new TestPositionSource;
        epoch = source->epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QVERIFY(recorder.setOptions(0, 0, 0, -1));
        recorder.start();
        source->report(point, 1, 20, -1, -1); // No speed.
        source->report(point, 2, 20, -1, 0.0);
        source->report(point, 3, 20, -1, 0.0000005);
        QCOMPARE(recorder.pointCount(), 0);
        source->report(point, 4, 20, -1, static_cast<double>(0.000001f));
        QCOMPARE(recorder.pointCount(), 1);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        auto *source = new TestPositionSource;
        source->epoch = epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.minimumSpeed(), -1);
        QCOMPARE(recorder.pointCount(), 1);
        recorder.start();
        source->report(point, 5, 20, -1, 0.0000005);
        QCOMPARE(recorder.pointCount(), 1);
        source->report(point, 6, 20, -1, 0.000002);
        QCOMPARE(recorder.pointCount(), 2);
    }
}

void MapViewTest::recordingActivityProfileDefaults()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    QString custom;
    {
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                               &settings, &profiles);
        QCOMPARE(recorder.activity(), QString());
        const QList<QPair<QString, QString>> defaults{
            {QStringLiteral("car"), QStringLiteral("car")},
            {QStringLiteral("pedestrian"), QStringLiteral("walking")},
            {QStringLiteral("bicycle"), QStringLiteral("road_cycling")},
            {QStringLiteral("boat"), QStringLiteral("motorboat")},
            {QStringLiteral("motorcycle"), QStringLiteral("adventure_motorcycling")},
            {QStringLiteral("horse"), QStringLiteral("horse_riding")},
            {QStringLiteral("moped"), QStringLiteral("motor_scooter")},
            {QStringLiteral("ski"), QStringLiteral("skiing")},
            {QStringLiteral("train"), QStringLiteral("train_riding")},
            {QStringLiteral("truck"), QStringLiteral("truck_hgv")}};
        for (const auto &[id, activity] : defaults) {
            QVERIFY(profiles.setAvailable(id, true));
            profiles.setActive(id);
            QCOMPARE(profiles.active(), id);
            QCOMPARE(recorder.activity(), activity);
        }
        profiles.setActive(QStringLiteral("car"));
        QVERIFY(recorder.setOptions(17, 0, 50, 0));
        QVERIFY(!settings.value(QStringLiteral("recording/options/car")).toMap()
                     .contains(QStringLiteral("activity")));
        QVERIFY(recorder.setActivity(QStringLiteral("car")));
        QCOMPARE(settings.value(QStringLiteral("recording/options/car")).toMap()
                     .value(QStringLiteral("activity")).toString(), QStringLiteral("car"));
        settings.remove(QStringLiteral("recording/options/car"));
        custom = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
        QVERIFY(!custom.isEmpty());
        profiles.setActive(custom);
        QCOMPARE(recorder.activity(), QStringLiteral("car"));
        QVERIFY(recorder.setActivity(QString()));
        QCOMPARE(recorder.activity(), QString());
        profiles.setActive(QStringLiteral("pedestrian"));
        QCOMPARE(recorder.activity(), QStringLiteral("walking"));
        profiles.setActive(custom);
        QCOMPARE(recorder.activity(), QString());
        QVERIFY(recorder.setOptions(18, 0, 50, 0));
        QVERIFY(settings.value(QStringLiteral("recording/options/") + custom).toMap()
                    .contains(QStringLiteral("activity")));
        settings.sync();
    }
    {
        QSettings reloaded(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
        ApplicationProfiles profiles(reloaded);
        const auto options = reloaded.value(QStringLiteral("recording/options/") + custom).toMap();
        QVERIFY(options.contains(QStringLiteral("activity")));
        profiles.setActive(custom);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                               &reloaded, &profiles);
        QCOMPARE(recorder.activity(), QString());
    }
}

void MapViewTest::opensRecordingFromDrawerWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    const auto findAction = [action](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == action
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findAction(findAction, drawerContent));
    auto *entry = findAction(findAction, drawerContent);
    revealControl(entry);
    saveScreenshot(window, QStringLiteral("phone-drawer-record-icon.png"));
    auto *touch = QTest::createTouchDevice();
    const auto entryPoint = sceneCenter(entry);
    QTest::touchEvent(window, touch).press(0, entryPoint, window);
    QTest::touchEvent(window, touch).release(0, entryPoint, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("recordingDialog"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
}

void MapViewTest::recordsTrackWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("widgets/default/panelOrder/landscape"),
                      QStringList{QStringLiteral("battery"), QStringLiteral("plain_time")});
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("monitoring"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_time"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_max_speed"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_avg_speed"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_moving_time"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_uphill"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_downhill"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_slope"), true));
    QVERIFY(profiles.moveWidget(QStringLiteral("trip_recording_time"), -1));
    const auto legacyLayout = profiles.widgetsForLayout(QStringLiteral("landscape"));
    QStringList legacyIds;
    for (const auto &entry : legacyLayout)
        legacyIds.append(entry.toMap().value(QStringLiteral("id")).toString());
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_time"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_max_speed")));
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_max_speed"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_avg_speed")));
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_avg_speed"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_moving_time")));
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_moving_time"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_uphill")));
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_uphill"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_downhill")));
    QVERIFY(legacyIds.indexOf(QStringLiteral("trip_recording_downhill"))
            < legacyIds.indexOf(QStringLiteral("trip_recording_slope")));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    Tracks tracks(path);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            property var recordingActions: []
            property string recordingStatus
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions, progress) {
                if (operation === "recording") {
                    recordingActions = actions
                    recordingStatus = text
                    available()
                }
            }
            function remove(operation) {
                if (operation === "recording") {
                    recordingActions = []
                    recordingStatus = ""
                }
            }
            function showResult(title, text) {}
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, first, 16);
    QTRY_COMPARE(map->zoom(), 16);

    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("toggleRecording")));
    QVERIFY(!recorder.addWaypoint(first, QStringLiteral("Invalid"), {}, {}));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("recordingError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), recorder.error());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        QVERIFY(!window->grabWindow().isNull());
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY2(item && item->isVisible() && item->isEnabled(), qPrintable(name));
        const auto position = sceneCenter(item);
        QVERIFY2(window->contentItem()->contains(position), qPrintable(name));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("recordingOptions"));
    const auto interval = [window] { return sceneItem(window->contentItem(), QStringLiteral("recordingInterval")); };
    QTRY_VERIFY(interval() && interval()->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-recording-settings.png"));
    tap(QStringLiteral("recordingInterval"));
    QTRY_VERIFY(interval()->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(interval()->property("currentValue").toInt(), 0);
    QCOMPARE(recorder.interval(), 5);
    tap(QStringLiteral("recordingActivity"));
    const auto activitySearch = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("searchTrackActivities"));
    };
    QTRY_VERIFY(activitySearch() && activitySearch()->isVisible());
    auto *accessibleSearch = QAccessible::queryAccessibleInterface(activitySearch());
    QVERIFY(accessibleSearch);
    QCOMPARE(accessibleSearch->role(), QAccessible::EditableText);
    QCOMPARE(accessibleSearch->text(QAccessible::Name), QStringLiteral("Search activities"));
    QVERIFY(activitySearch()->setProperty("text", QStringLiteral("no such activity 12345")));
    auto *noActivities = sceneItem(window->contentItem(), QStringLiteral("noTrackActivities"));
    QTRY_VERIFY(noActivities && noActivities->isVisible());
    auto *accessibleEmpty = QAccessible::queryAccessibleInterface(noActivities);
    QVERIFY(accessibleEmpty);
    QCOMPARE(accessibleEmpty->text(QAccessible::Name), QStringLiteral("No matching activities"));
    QVERIFY(activitySearch()->setProperty("text", QStringLiteral("Hiking")));
    QTRY_VERIFY(!noActivities->isVisible());
    const auto hiking = QStringLiteral("trackActivity-hiking");
    const auto activityRow = [window, hiking] {
        return sceneItem(window->contentItem(), hiking);
    };
    QTRY_VERIFY(activityRow() && activityRow()->isVisible()
                && window->contentItem()->contains(sceneCenter(activityRow())));
    window->grabWindow();
    tap(hiking);
    QTRY_VERIFY(!activitySearch() || !activitySearch()->isVisible());
    QVERIFY(recorder.activity().isEmpty());
    tap(QStringLiteral("applyRecordingOptions"));
    QTRY_COMPARE(recorder.interval(), 0);
    QCOMPARE(recorder.activity(), QStringLiteral("hiking"));

    tap(QStringLiteral("toggleRecording"));
    QTRY_COMPARE(recorder.state(), TrackRecorder::Recording);
    QVERIFY(!location.following());
    // Keep the first fix fresh while controlling point and segment-marker ordering
    // independently of the duration of touch interactions.
    source->epoch = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch(), Qt::UTC);
    const auto firstEpoch = source->epoch;
    const auto setMarkerTime = [&](int afterSeconds) {
        const auto connection = QStringLiteral("recording-marker-fixture");
        bool updated = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory.filePath(QStringLiteral("recording.sqlite")));
            if (db.open()) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral("UPDATE explicit_breaks SET marker_time = ? WHERE after_fix = ?"));
                query.addBindValue(source->epoch.toMSecsSinceEpoch() + afterSeconds * 1000 + 500);
                query.addBindValue(source->epoch.toMSecsSinceEpoch() + afterSeconds * 1000);
                updated = query.exec() && query.numRowsAffected() == 1;
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return updated;
    };
    source->report(first, 1, 200); // Poor accuracy.
    QCOMPARE(recorder.pointCount(), 0);
    source->report(first, 2);
    source->report(second, 3);
    QTRY_COMPARE(recorder.pointCount(), 2);
    QVERIFY(recorder.canSave());
    QVERIFY(recorder.distance() > 100 && recorder.distance() < 120);
    QCOMPARE(recorder.duration(), 1.0);
    QCOMPARE(recorder.movingTime(), 1.0);
    QVERIFY(std::abs(recorder.tripAverageSpeed() - recorder.distance()) < 0.001);
    auto *recordingDialog = window->findChild<QObject *>(QStringLiteral("recordingDialog"));
    QVERIFY(recordingDialog && QMetaObject::invokeMethod(recordingDialog, "close"));
    const auto widget = [window](const QString &id) {
        return sceneItem(window->contentItem(), QStringLiteral("mapWidget-") + id);
    };
    QTRY_VERIFY(widget(QStringLiteral("monitoring")) && widget(QStringLiteral("monitoring"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_time")) && widget(QStringLiteral("trip_recording_time"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_max_speed")) && widget(QStringLiteral("trip_recording_max_speed"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_avg_speed")) && widget(QStringLiteral("trip_recording_avg_speed"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_moving_time")) && widget(QStringLiteral("trip_recording_moving_time"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_uphill")) && widget(QStringLiteral("trip_recording_uphill"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_downhill")) && widget(QStringLiteral("trip_recording_downhill"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_moving_time"))->property("text").toString().contains(QStringLiteral("0:01 min")));
    auto *widgetPanel = sceneItem(window->contentItem(), QStringLiteral("deviceWidgetPanel"));
    QVERIFY(widgetPanel);
    const auto checkMovingTime = [widgetPanel](double seconds, const QString &expected) {
        QVariant result;
        QVERIFY(QMetaObject::invokeMethod(widgetPanel, "movingTimeDuration",
                                          Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, seconds)));
        QCOMPARE(result.toString(), expected);
    };
    checkMovingTime(59.9, QStringLiteral("0:59 min"));
    checkMovingTime(60, QStringLiteral("1:00 min"));
    checkMovingTime(3601, QStringLiteral("1:00:01 min"));
    QVERIFY(widget(QStringLiteral("trip_recording_avg_speed"))->property("text").toString().contains(QStringLiteral("km/h")));
    QCOMPARE(recorder.maximumSpeed(), 2.5);
    QVERIFY(widget(QStringLiteral("trip_recording_max_speed"))->property("text").toString().contains(QStringLiteral("9")));
    QVERIFY(widget(QStringLiteral("trip_recording_time"))->property("text").toString().contains(QStringLiteral("1 s")));
    tap(QStringLiteral("mapWidget-monitoring"));
    QTRY_VERIFY(recordingDialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-recording.png"));
    tap(QStringLiteral("nextRecordingSegment"));
    QTRY_VERIFY(recorder.segmentPending());
    QVERIFY(setMarkerTime(3));
    source->report(second, 4);
    const auto secondEpoch = source->epoch;
    QTRY_VERIFY(!recorder.segmentPending());
    source->report(first, 5);
    QTRY_COMPARE(recorder.visibleSegments().size(), 2);
    QCOMPARE(recorder.duration(), 2.0);

    tap(QStringLiteral("continueRecording"));
    QTRY_COMPARE(recorder.pointCount(), 0);
    QCOMPARE(recorder.maximumSpeed(), 0.0);
    QCOMPARE(recorder.tripAverageSpeed(), 0.0);
    QCOMPARE(recorder.movingTime(), 0.0);
    QCOMPARE(tracks.rowCount(), 1);
    const auto firstRecordingFile = tracks.fileName(0);
    for (int i = 0; i < 5; ++i)
        source->report(QPointF(first.x() + i * 0.001, first.y()), 6 + i, 20, -1, 2, 100 + 10 * i);
    QVERIFY(recorder.startNewSegment());
    QVERIFY(setMarkerTime(10));
    for (int i = 0; i < 5; ++i)
        source->report(QPointF(first.x() + i * 0.001, first.y()), 11 + i, 20, -1, 2, 100 - 5 * i);
    QCOMPARE(recorder.ascent(), 40.0);
    QCOMPARE(recorder.descent(), 20.0);
    QVERIFY(recorder.lastUphillSlope() > 0);
    QVERIFY(recorder.lastDownhillSlope() > 0);
    QCOMPARE(recorder.lastUphillMaximumSpeed(), 2.0);
    QCOMPARE(recorder.lastDownhillMaximumSpeed(), 2.0);
    QVERIFY(recorder.lastUphillAverageSpeed() > 0);
    QVERIFY(recorder.lastDownhillAverageSpeed() > 0);
    QCOMPARE(recorder.lastUphillMovingTime(), 4.0);
    QCOMPARE(recorder.lastDownhillMovingTime(), 4.0);
    QVERIFY(QMetaObject::invokeMethod(recordingDialog, "close"));
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    waitForLayers(window);
    tap(QStringLiteral("configureMapWidgets"));
    waitForLayers(window);
    auto *widgetsPage = sceneItem(window->contentItem(), QStringLiteral("widgetsPage"));
    QVERIFY(widgetsPage);
    auto *scroll = qobject_cast<QQuickItem *>(widgetsPage->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_max_speed"));
    QVERIFY(placement);
    auto *content = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    const auto y = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, y - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_max_speed"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_avg_speed"));
    QVERIFY(placement);
    const auto averageY = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, averageY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_avg_speed"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_moving_time"));
    QVERIFY(placement);
    const auto movingY = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, movingY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_moving_time"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_uphill"));
    QVERIFY(placement);
    const auto ascentY = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, ascentY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_uphill"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_downhill"));
    QVERIFY(placement);
    const auto descentY = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, descentY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_downhill"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-trip_recording_slope"));
    QVERIFY(placement);
    const auto slopeY = placement->mapToItem(content, QPointF(0, placement->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, slopeY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(placement))));
    tap(QStringLiteral("widgetPlacement-trip_recording_slope"));
    tap(QStringLiteral("widgetPlacementChoice"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetPlacementOption-left")));
    tap(QStringLiteral("widgetPlacementOption-left"));
    tap(QStringLiteral("widgetPlacementConfirm"));
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("plain_time"), QStringLiteral("left")));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("plain_time"), true));
    const auto leftIds = [&profiles](const QString &layout) {
        QStringList ids;
        for (const auto &entry : profiles.widgetsForLayout(layout)) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("placement")) == QLatin1String("left"))
                ids.append(widget.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    QCOMPARE(leftIds(QStringLiteral("portrait")),
             (QStringList{QStringLiteral("plain_time"), QStringLiteral("trip_recording_max_speed"), QStringLiteral("trip_recording_avg_speed"), QStringLiteral("trip_recording_moving_time"), QStringLiteral("trip_recording_uphill"), QStringLiteral("trip_recording_downhill"), QStringLiteral("trip_recording_slope")}));
    const auto landscape = profiles.widgetsForLayout(QStringLiteral("landscape"));
    QVERIFY(profiles.moveWidgetInPanel(QStringLiteral("trip_recording_slope"), -1, QStringLiteral("portrait")));
    QCOMPARE(leftIds(QStringLiteral("portrait")),
             (QStringList{QStringLiteral("plain_time"), QStringLiteral("trip_recording_max_speed"), QStringLiteral("trip_recording_avg_speed"), QStringLiteral("trip_recording_moving_time"), QStringLiteral("trip_recording_uphill"), QStringLiteral("trip_recording_slope"), QStringLiteral("trip_recording_downhill")}));
    QCOMPARE(profiles.widgetsForLayout(QStringLiteral("landscape")), landscape);
    ApplicationProfiles placementReopened(settings);
    QCOMPARE(placementReopened.widgetsForLayout(QStringLiteral("portrait")), profiles.widgetsForLayout(QStringLiteral("portrait")));
    QCOMPARE(placementReopened.widgetsForLayout(QStringLiteral("landscape")), landscape);
    placementReopened.setActive(QStringLiteral("car"));
    for (const auto &entry : placementReopened.widgets()) {
        const auto w = entry.toMap();
        if (w.value(QStringLiteral("id")) == QLatin1String("trip_recording_slope"))
            QCOMPARE(w.value(QStringLiteral("placement")).toString(), QStringLiteral("right"));
    }
    placementReopened.setActive(QStringLiteral("default"));
    QCOMPARE(placementReopened.widgetsForLayout(QStringLiteral("portrait")), profiles.widgetsForLayout(QStringLiteral("portrait")));
    QVERIFY(QMetaObject::invokeMethod(widgetsPage, "closeRequested"));
    waitForLayers(window);
    auto *profilesPage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
    QVERIFY(profilesPage && QMetaObject::invokeMethod(profilesPage, "closeRequested"));
    waitForLayers(window);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_max_speed")) && widget(QStringLiteral("trip_recording_max_speed"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_max_speed"))->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(widget(QStringLiteral("plain_time")) && widget(QStringLiteral("plain_time"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_avg_speed")) && widget(QStringLiteral("trip_recording_avg_speed"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_avg_speed"))->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_moving_time")) && widget(QStringLiteral("trip_recording_moving_time"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_moving_time"))->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_uphill")) && widget(QStringLiteral("trip_recording_uphill"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_uphill"))->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_downhill")) && widget(QStringLiteral("trip_recording_downhill"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_downhill"))->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_slope")) && widget(QStringLiteral("trip_recording_slope"))->isVisible());
    QVERIFY(widget(QStringLiteral("trip_recording_slope"))->mapToScene(QPointF()).x() < window->width() / 2);
    QVERIFY(widget(QStringLiteral("trip_recording_uphill"))->mapToScene(QPointF()).y()
            < widget(QStringLiteral("trip_recording_slope"))->mapToScene(QPointF()).y());
    QVERIFY(widget(QStringLiteral("trip_recording_slope"))->mapToScene(QPointF()).y()
            < widget(QStringLiteral("trip_recording_downhill"))->mapToScene(QPointF()).y());
    saveScreenshot(window, QStringLiteral("phone-recording-slope-placement.png"));
    tap(QStringLiteral("mapWidget-trip_recording_max_speed"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_max_speed"))->property("text").toString().contains(QStringLiteral("last downhill")));
    tap(QStringLiteral("mapWidget-trip_recording_avg_speed"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_avg_speed"))->property("text").toString().contains(QStringLiteral("last downhill")));
    tap(QStringLiteral("mapWidget-trip_recording_avg_speed"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_avg_speed"))->property("text").toString().contains(QStringLiteral("last uphill")));
    QVERIFY(widget(QStringLiteral("trip_recording_max_speed"))->property("text").toString().contains(QStringLiteral("last downhill")));
    tap(QStringLiteral("mapWidget-trip_recording_moving_time"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_moving_time"))->property("text").toString().contains(QStringLiteral("Last downhill moving time")));
    QVERIFY(widget(QStringLiteral("trip_recording_moving_time"))->property("text").toString().contains(QStringLiteral("0:04 min")));
    tap(QStringLiteral("mapWidget-trip_recording_moving_time"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_moving_time"))->property("text").toString().contains(QStringLiteral("Last uphill moving time")));
    QVERIFY(widget(QStringLiteral("trip_recording_avg_speed"))->property("text").toString().contains(QStringLiteral("last uphill")));
    QVERIFY(widget(QStringLiteral("trip_recording_moving_time"))->property("text").toString().contains(QStringLiteral("0:04 min")));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_slope")) && widget(QStringLiteral("trip_recording_slope"))->isVisible());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_slope"))->property("text").toString().contains(QString::number(recorder.lastUphillSlope()) + QStringLiteral(" %")));
    tap(QStringLiteral("mapWidget-trip_recording_slope"));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_slope"))->property("text").toString().contains(QStringLiteral("Last downhill slope")));
    QVERIFY(widget(QStringLiteral("trip_recording_slope"))->property("text").toString().contains(QString::number(recorder.lastDownhillSlope()) + QStringLiteral(" %")));
    ApplicationProfiles slopeReopened(settings);
    QCOMPARE(slopeReopened.widgets(), profiles.widgets());
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_uphill"))->property("text").toString().contains(QStringLiteral("40 m")));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_downhill"))->property("text").toString().contains(QStringLiteral("20 m")));
    saveScreenshot(window, QStringLiteral("phone-recording-elevation.png"));
    tap(QStringLiteral("mapWidget-monitoring"));
    QTRY_VERIFY(recordingDialog->property("opened").toBool());
    tap(QStringLiteral("continueRecording"));
    QTRY_COMPARE(recorder.pointCount(), 0);
    QCOMPARE(recorder.ascent(), 0.0);
    QCOMPARE(recorder.descent(), 0.0);
    QCOMPARE(recorder.lastUphillSlope(), 0);
    QCOMPARE(recorder.lastDownhillSlope(), 0);
    QCOMPARE(recorder.lastUphillMovingTime(), 0.0);
    QCOMPARE(recorder.lastDownhillMovingTime(), 0.0);
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_uphill"))->property("text").toString().contains(QStringLiteral("0 m")));
    QTRY_VERIFY(widget(QStringLiteral("trip_recording_downhill"))->property("text").toString().contains(QStringLiteral("0 m")));
    source->report(first, 16);
    source->report(second, 17);
    QTRY_COMPARE(recorder.pointCount(), 2);

    QVERIFY(QMetaObject::invokeMethod(recordingDialog, "close"));
    window->close();
    const auto keepRunning = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("keepRunningInBackground"));
    };
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && keepRunning()->isEnabled());
    tap(QStringLiteral("keepRunningInBackground"));
    QTRY_VERIFY(!window->isVisible());
    const auto notificationAction = [&notificationFixture](const QString &actionName) {
        QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
                                         Q_ARG(QString, QStringLiteral("recording")),
                                         Q_ARG(QString, actionName)));
    };
    const auto notificationActions = [&notificationFixture] {
        return notificationFixture->property("recordingActions").value<QJSValue>().toVariant().toStringList();
    };
    QTRY_VERIFY(notificationActions().contains(QStringLiteral("pause")));
    QTRY_VERIFY(notificationActions().contains(QStringLiteral("save")));
    QVERIFY(notificationFixture->property("recordingStatus").toString().startsWith(QStringLiteral("Recording")));
    const auto draftPoints = recorder.pointCount();
    notificationAction(QStringLiteral("pause"));
    QTRY_COMPARE(recorder.state(), TrackRecorder::Paused);
    QCOMPARE(recorder.pointCount(), draftPoints);
    QTRY_VERIFY(notificationActions().contains(QStringLiteral("resume")));
    QVERIFY(notificationFixture->property("recordingStatus").toString().startsWith(QStringLiteral("Paused")));
    notificationAction(QStringLiteral("resume"));
    QTRY_COMPARE(recorder.state(), TrackRecorder::Recording);
    QCOMPARE(recorder.pointCount(), draftPoints);
    notificationAction(QStringLiteral("save"));
    QTRY_COMPARE(recorder.pointCount(), 0);
    QCOMPARE(recorder.distance(), 0.0);
    QCOMPARE(recorder.duration(), 0.0);
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    QCOMPARE(tracks.rowCount(), 3);
    QVERIFY(!window->isVisible());

    source->report(first, 18);
    source->report(second, 19);
    notificationAction(QStringLiteral("default"));
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(recordingDialog->property("opened").toBool());
    tap(QStringLiteral("toggleRecording"));
    QTRY_COMPARE(recorder.state(), TrackRecorder::Paused);
    source->report(first, 20);
    QCOMPARE(recorder.pointCount(), 2);
    const auto saveButton = [window] { return sceneItem(window->contentItem(), QStringLiteral("saveRecording")); };
    QTRY_VERIFY(saveButton() && saveButton()->isVisible());
    window->grabWindow();
    tap(QStringLiteral("saveRecording"));
    QTRY_COMPARE(recorder.state(), TrackRecorder::Idle);
    QCOMPARE(tracks.rowCount(), 4);
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff0000));

    const QDir folder(path);
    const auto files = folder.entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(files.size(), 4);
    for (int row = 0; row < tracks.rowCount(); ++row)
        QCOMPARE(tracks.activity(row), QStringLiteral("hiking"));
    QVERIFY(files.contains(firstRecordingFile));
    const auto saved = OsmAnd::GpxDocument::loadFrom(folder.filePath(firstRecordingFile));
    QVERIFY(saved);
    const auto segments = saved->tracks.first()->segments;
    QCOMPARE(segments.size(), 2);
    const auto point = segments.first()->points.first();
    QCOMPARE(point->timestamp.toSecsSinceEpoch(), firstEpoch.toSecsSinceEpoch() + 2);
    QCOMPARE(point->elevation, 35.0);
    QCOMPARE(point->horizontalDilutionOfPrecision, 20.0);
    QCOMPARE(point->speed, 2.5);
    QCOMPARE(segments.last()->points.first()->timestamp.toSecsSinceEpoch(), secondEpoch.toSecsSinceEpoch() + 4);
}

void MapViewTest::filtersRecordingFixes()
{
    // A failed first fix must leave the persisted boundary available for retry,
    // and a successful retry must remain a separate segment after restart.
    for (const bool restartBeforeRetry : {false, true}) {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
        QDateTime epoch;
        const QPointF point(24.159547, 56.92607);
        const QPointF distant(24.1612, 56.92732);
        const auto retry = [&](TrackRecorder &recorder, TestPositionSource *source) {
            recorder.start();
            source->report(point, 9);
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(!recorder.segmentPending());
            source->report(distant, 15);
            QCOMPARE(recorder.pointCount(), 4);
        };
        {
            auto *source = new TestPositionSource;
            epoch = source->epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            recorder.start();
            source->report(distant, 1);
            source->report(point, 7);
            QVERIFY(recorder.startNewSegment());
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            QVERIFY(recorder.segmentPending());
            recorder.start();
            {
                auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("segment-fix-failure"));
                db.setDatabaseName(database);
                QVERIFY(db.open());
                QSqlQuery query(db);
                QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_segment_fix BEFORE INSERT ON fixes "
                                                  "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
                source->report(point, 8);
                QCOMPARE(recorder.state(), TrackRecorder::Paused);
                QCOMPARE(recorder.pointCount(), 2);
                QVERIFY(recorder.segmentPending());
                QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_segment_fix")));
                db.close();
            }
            QSqlDatabase::removeDatabase(QStringLiteral("segment-fix-failure"));
            if (!restartBeforeRetry)
                retry(recorder, source);
        }
        if (restartBeforeRetry) {
            // Restart with the failed first fix still pending before retrying.
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            retry(recorder, source);
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 4);
            QVERIFY(!recorder.segmentPending());
            const auto segments = recorder.visibleSegments();
            QCOMPARE(segments.size(), 2);
            QCOMPARE(segments.first().points, (QList<QPointF>{distant, point}));
            QCOMPARE(segments.last().points, (QList<QPointF>{point, distant}));
        }
    }

    {
        const QTemporaryDir segmentDirectory;
        QVERIFY(segmentDirectory.isValid());
        Tracks segmentTracks(segmentDirectory.filePath(QStringLiteral("tracks")));
        auto *segmentSource = new TestPositionSource;
        MapLocation segmentLocation(segmentSource);
        TrackRecorder segmentRecorder(segmentTracks, segmentLocation,
                                      segmentDirectory.filePath(QStringLiteral("draft.sqlite")));
        QVERIFY(segmentRecorder.setOptions(5, 50, 20, 7));
        segmentRecorder.start();
        const QPointF point(24.159547, 56.92607);
        const QPointF distantPoint(24.1612, 56.92732);
        segmentSource->report(distantPoint, -1);
        segmentSource->report(point, 5);
        QCOMPARE(segmentRecorder.pointCount(), 2);
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("manual-boundary-failure"));
            db.setDatabaseName(segmentDirectory.filePath(QStringLiteral("draft.sqlite")));
            QVERIFY(db.open());
            {
                QSqlQuery query(db);
                QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_manual_boundary BEFORE INSERT ON segment_break "
                                                  "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
                QVERIFY(!segmentRecorder.startNewSegment());
                QCOMPARE(segmentRecorder.state(), TrackRecorder::Recording);
                QCOMPARE(segmentRecorder.pointCount(), 2);
                QVERIFY(!segmentRecorder.segmentPending());
                QVERIFY(!segmentRecorder.error().isEmpty());
                QVERIFY(query.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM explicit_breaks), "
                                                  "(SELECT COUNT(*) FROM segment_break)")));
                QVERIFY(query.next());
                QCOMPARE(query.value(0).toInt(), 0);
                QCOMPARE(query.value(1).toInt(), 0);
                QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_manual_boundary")));
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("manual-boundary-failure"));
        QVERIFY(segmentRecorder.startNewSegment());
        QVERIFY(segmentRecorder.error().isEmpty());
        segmentSource->report(point, 5); // Duplicate timestamps remain invalid.
        segmentSource->report(point, 6, 21); // Accuracy filter still applies.
        segmentSource->report(point, 6, 20, -1, 1.0); // Speed filter still applies.
        QVERIFY(segmentRecorder.segmentPending());
        QCOMPARE(segmentRecorder.pointCount(), 2);
        segmentSource->report(point, 6); // Within both old interval and distance.
        QCOMPARE(segmentRecorder.pointCount(), 3);
        QVERIFY(!segmentRecorder.segmentPending());
        segmentSource->report(distantPoint, 7); // Still within the usual interval.
        segmentSource->report(point, 12); // Still within the usual distance.
        QCOMPARE(segmentRecorder.pointCount(), 3);
        segmentSource->report(distantPoint, 13);
        QCOMPARE(segmentRecorder.pointCount(), 4);
        const auto segments = segmentRecorder.visibleSegments();
        QCOMPARE(segments.size(), 2);
        QCOMPARE(segments.first().points, (QList<QPointF>{distantPoint, point}));
        QCOMPARE(segments.last().points, (QList<QPointF>{point, distantPoint}));
    }

    // Export reconstruction differs from the live three-minute gap.
    const qint64 base = QDateTime(QDate(2026, 12, 5), QTime(12, 0), QTimeZone::UTC).toMSecsSinceEpoch();
    // Both Android thresholds are strict; establish a short previous interval.
    const QList<RecordingSplitEvent> gaps = {
        {base, 0, false, false}, {base + 1000, 1, false, false},
        {base + 361000, 2, false, false}, {base + 7561000, 3, false, false}
    };
    const auto split = splitRecordedEvents(gaps, true);
    QCOMPARE(split.size(), 2);
    QCOMPARE(split.at(0).segments.size(), 2);
    QCOMPARE(split.at(0).segments.at(0), (QList<int>{0, 1}));
    QCOMPARE(split.at(0).segments.at(1), (QList<int>{2}));
    QCOMPARE(split.at(1).segments.first(), (QList<int>{3}));
    // At six minutes the alternative tenfold interval test is also strict.
    // One millisecond below ten times the preceding interval stays together.
    for (const qint64 delta : {qint64(399999), qint64(400000), qint64(400001)}) {
        const auto boundary = splitRecordedEvents({
            {base, 0, false, false}, {base + 40000, 1, false, false},
            {base + 40000 + delta, 2, false, false}}, true);
        QCOMPARE(boundary.size(), 1);
        QCOMPARE(boundary.first().segments.size(), delta < 400000 ? 1 : 2);
    }
    for (const qint64 delta : {qint64(359999), qint64(360000), qint64(360001),
                                qint64(7199999), qint64(7200000), qint64(7200001)}) {
        const QList<RecordingSplitEvent> events = {
            {base, 0, false, false}, {base + 1000, 1, false, false},
            {base + 1000 + delta, 2, false, false}};
        const auto automatic = splitRecordedEvents(events, true);
        QCOMPARE(automatic.size(), delta < 7200000 ? 1 : 2);
        if (delta < 7200000)
            QCOMPARE(automatic.first().segments.size(), delta < 360000 ? 1 : 2);
        const auto disabled = splitRecordedEvents(events, false);
        QCOMPARE(disabled.size(), 1);
        QCOMPARE(disabled.first().segments.first(), (QList<int>{0, 1, 2}));
    }
    // The tenfold rule precedes even the two-hour track boundary.
    const auto longPrevious = splitRecordedEvents({
        {base, 0, false, false}, {base + 1000000, 1, false, false},
        {base + 8200000, 2, false, false}}, true);
    QCOMPARE(longPrevious.size(), 1);
    QCOMPARE(longPrevious.last().segments.last(), (QList<int>{0, 1, 2}));
    // Explicit breaks split even with auto-splitting disabled, and an exact
    // two-hour marker starts a new track without becoming a recorded fix.
    for (const qint64 delta : {qint64(7199999), qint64(7200000)}) {
        const auto boundary = splitRecordedEvents({
            {base, 0, false, false}, {base + delta, -1, true, false},
            {base + delta + 1000, 1, false, false}}, false);
        QCOMPARE(boundary.size(), delta < 7200000 ? 1 : 2);
        QCOMPARE(boundary.last().segments.last(), (QList<int>{1}));
    }
    const auto unsplit = splitRecordedEvents(gaps, false);
    QCOMPARE(unsplit.size(), 1);
    QCOMPARE(unsplit.first().segments.first(), (QList<int>{0, 1, 2, 3}));
    const QList<RecordingSplitEvent> markers = {
        {base, 0, false, false}, {base + 1000, -1, true, false},
        {base + 2000, 1, false, false}, {base + 3000, 2, false, true}
    };
    const auto explicitAndLegacy = splitRecordedEvents(markers, false);
    QCOMPARE(explicitAndLegacy.size(), 1);
    QCOMPARE(explicitAndLegacy.first().segments.size(), 3);
QCOMPARE(explicitAndLegacy.first().segments.at(1), (QList<int>{1}));
QCOMPARE(explicitAndLegacy.first().segments.at(2), (QList<int>{2}));
    // A legacy boundary survives the transition to new-format rows.
    const auto migration = splitRecordedEvents({
        {base, 0, false, false}, {base + 1000, 1, false, true},
        {base + 2000, 2, false, false}}, false);
    QCOMPARE(migration.size(), 1);
    QCOMPARE(migration.first().segments.size(), 2);
    QCOMPARE(migration.first().segments.last(), (QList<int>{1, 2}));
    // Events are sorted by stored timestamp; equal times retain insertion order.
    const auto ordering = splitRecordedEvents({
        {base + 2000, 2, false, false}, {base, 0, false, false},
        {base + 1000, 1, false, false}, {base + 1000, -1, true, false}}, false);
    QCOMPARE(ordering.size(), 1);
    QCOMPARE(ordering.first().segments.size(), 2);
    QCOMPARE(ordering.first().segments.first(), (QList<int>{0, 1}));
    QCOMPARE(ordering.first().segments.last(), (QList<int>{2}));
    // Crossing midnight alone does not start a new Android GPX file: the
    // date belongs to the event that created the track.
    const auto midnight = QDateTime(QDate(2026, 12, 4), QTime(23, 59, 59),
                                    QTimeZone::systemTimeZone()).toMSecsSinceEpoch();
    const auto overnight = splitRecordedEvents({
        {midnight, 0, false, false}, {midnight + 2000, 1, false, false}}, true);
    QCOMPARE(overnight.size(), 1);
    QCOMPARE(overnight.first().date, QDate(2026, 12, 4));
    QCOMPARE(overnight.first().segments.first(), (QList<int>{0, 1}));

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("trip.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    for (int kmh = 1; kmh <= 7; ++kmh) {
        QSettings boundarySettings(directory.filePath(QStringLiteral("speed-%1.ini").arg(kmh)),
                                   QSettings::IniFormat);
        auto *boundarySource = new TestPositionSource;
        boundarySource->epoch = QDateTime::currentDateTimeUtc().addSecs(-10);
        MapLocation boundaryLocation(boundarySource);
        TrackRecorder boundary(tracks, boundaryLocation,
                               directory.filePath(QStringLiteral("speed-%1.sqlite").arg(kmh)),
                               &boundarySettings);
        QVERIFY(boundary.setOptions(0, 0, 0, kmh));
        boundary.start();

        const float threshold = kmh / 3.6f;
        boundarySource->report(first, 1, 20, -1, std::nextafter(threshold, 0.0f));
        QCOMPARE(boundary.pointCount(), 0);
        boundarySource->report(first, 2, 20, -1, threshold);
        QCOMPARE(boundary.pointCount(), 1);
        boundarySource->report(second, 3, 20, -1,
                               std::nextafter(threshold, std::numeric_limits<float>::infinity()));
        QCOMPARE(boundary.pointCount(), 2);
    }

    QDateTime recordingEpoch;
    {
        auto *source = new TestPositionSource;
        recordingEpoch = source->epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QVERIFY(!recorder.setOptions(-1, 0, 0, 0));
        QVERIFY(!recorder.startNewSegment());
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(recorder.autoSplit());
        QVERIFY(recorder.setAutoSplit(false));
        QVERIFY(recorder.setOptions(5, 50, 20, 7));
        QVERIFY(!recorder.setActivity(QStringLiteral("nonexistent-activity")));
        QVERIFY(recorder.setActivity(QStringLiteral("hiking")));
        recorder.start();
        source->report(first, 1, -1); // No accuracy.
        source->report(first, 2, 20, -1, -1); // No speed.
        source->report(first, 3, 21);
        source->report(first, 4, 20, -1, 1.0);
        source->report(first, 4, 100, -1, 100.0); // Rejected accuracy must not affect the maximum.
        QCOMPARE(recorder.pointCount(), 0);
        source->report(first, 5);
        source->report(second, 10); // Exactly the interval.
        source->report(first, 11); // No movement.
        QCOMPARE(recorder.pointCount(), 1);
        source->report(second, 12, 20, -1, 8.0);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.maximumSpeed(), 8.0);
        QCOMPARE(recorder.movingTime(), 7.0);
        QVERIFY(std::abs(recorder.tripAverageSpeed() - recorder.distance() / 7.0) < 0.001);
        QCOMPARE(recorder.duration(), 7.0);
        QVERIFY(recorder.startNewSegment());
        QVERIFY(!recorder.startNewSegment());
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(recorder.autoSplit());
        QCOMPARE(recorder.minimumDistance(), 0);
        QCOMPARE(recorder.maximumAccuracy(), 50);
        QCOMPARE(recorder.minimumSpeed(), 0);
        QVERIFY(recorder.activity().isEmpty());
    }

    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("recording-break-inspection"));
        inspection.setDatabaseName(database);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT after_fix, marker_time FROM explicit_breaks")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toLongLong(), recordingEpoch.addSecs(12).toMSecsSinceEpoch());
        QVERIFY(query.value(1).toLongLong() > 0);
        QVERIFY(!query.next());
        inspection.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("recording-break-inspection"));

    profiles.setActive(QStringLiteral("bicycle"));
    auto *source = new TestPositionSource;
    source->epoch = recordingEpoch;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, database, &settings, &profiles);
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    QVERIFY(!recorder.autoSplit());
    QCOMPARE(recorder.minimumDistance(), 50);
    QCOMPARE(recorder.maximumAccuracy(), 20);
    QCOMPARE(recorder.minimumSpeed(), 7);
    QCOMPARE(recorder.activity(), QStringLiteral("hiking"));
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.duration(), 7.0);
    QCOMPARE(recorder.maximumSpeed(), 8.0);
    QCOMPARE(recorder.movingTime(), 7.0);
    QVERIFY(std::abs(recorder.tripAverageSpeed() - recorder.distance() / 7.0) < 0.001);
    const double distance = recorder.distance();
    recorder.start();
    source->report(second, 12); // Duplicate timestamp must not consume the boundary.
    QVERIFY(recorder.segmentPending());
    source->report(second, 13, 21); // The pending segment does not bypass the accuracy limit.
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 2);
    source->report(second, 14, 20, -1, 1.0); // Nor does it bypass the minimum speed.
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 2);
    source->report(first, 18);
    QVERIFY(!recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 3);
    QCOMPARE(recorder.distance(), distance);
    QCOMPARE(recorder.duration(), 7.0);
    QCOMPARE(recorder.movingTime(), 7.0);
    QVERIFY(std::abs(recorder.tripAverageSpeed() - distance / 13.0) < 0.001);
    QVERIFY(recorder.setOptions(0, 0, 0, -1));
    source->report(first, 19, -1, -1, 0.0);
    QCOMPARE(recorder.pointCount(), 3);
    source->report(first, 20, -1, -1, 0.01);
    QCOMPARE(recorder.pointCount(), 4);
    QCOMPARE(recorder.movingTime(), 7.0); // A stationary accepted fix is not moving.
    QCOMPARE(recorder.visibleSegments().size(), 2);
    QVERIFY(recorder.finish());
    QCOMPARE(recorder.maximumSpeed(), 0.0);
    QCOMPARE(recorder.tripAverageSpeed(), 0.0);
    QCOMPARE(recorder.movingTime(), 0.0);
    QCOMPARE(tracks.activity(0), QStringLiteral("hiking"));

    // A wall-clock break after delayed provider timestamps remains after those
    // fixes in exported event order, even though the live view is segmented.
    const auto delayedDb = directory.filePath(QStringLiteral("delayed-marker.sqlite"));
    QDateTime delayedEpoch;
    {
        auto *delayedSource = new TestPositionSource;
        delayedEpoch = delayedSource->epoch;
        MapLocation delayedLocation(delayedSource);
        TrackRecorder delayed(tracks, delayedLocation, delayedDb);
        QVERIFY(delayed.setOptions(5, 50, 0, 0));
        delayed.start();
        delayedSource->report(first, 1);
        delayedSource->report(second, 7);
        QVERIFY(delayed.startNewSegment());
        delayedSource->report(second, 8);
        delayedSource->report(first, 15);
        QCOMPARE(delayed.pointCount(), 4);
        QCOMPARE(delayed.visibleSegments().size(), 2);
    }
    {
        auto *delayedSource = new TestPositionSource;
        delayedSource->epoch = delayedEpoch;
        MapLocation delayedLocation(delayedSource);
        TrackRecorder recovered(tracks, delayedLocation, delayedDb);
        QCOMPARE(recovered.state(), TrackRecorder::Paused);
        QCOMPARE(recovered.pointCount(), 4);
        QVERIFY(!recovered.segmentPending());
        QCOMPARE(recovered.visibleSegments().size(), 2);
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("delayed-marker-check"));
            db.setDatabaseName(delayedDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT after_fix, marker_time FROM explicit_breaks")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), delayedEpoch.addSecs(7).toMSecsSinceEpoch());
            QVERIFY(query.value(1).toLongLong() > delayedEpoch.addSecs(15).toMSecsSinceEpoch());
            QVERIFY(!query.next());
        }
        QSqlDatabase::removeDatabase(QStringLiteral("delayed-marker-check"));
        const int before = tracks.count();
        QVERIFY2(recovered.finish(), qPrintable(recovered.error()));
        QCOMPARE(tracks.count(), before + 1);
        const auto saved = OsmAnd::GpxDocument::loadFrom(
            QDir(directory.filePath(QStringLiteral("tracks"))).filePath(tracks.fileName(before)));
        QVERIFY(saved);
        QCOMPARE(saved->tracks.size(), 1);
        QCOMPARE(saved->tracks.first()->segments.size(), 1);
        const auto points = saved->tracks.first()->segments.first()->points;
        QCOMPARE(points.size(), 4);
        QCOMPARE(points.last()->timestamp.toMSecsSinceEpoch(), delayedEpoch.addSecs(15).toMSecsSinceEpoch());
    }

    // Android records an unavailable location speed as zero. Its analysis derives
    // speed only until the first positive recorded speed, including after recovery.
    const auto fallbackDatabase = directory.filePath(QStringLiteral("fallback.sqlite"));
    QDateTime fallbackEpoch;
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackEpoch = fallbackSource->epoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QVERIFY(fallback.setOptions(0, 0, 0, 0));
        fallback.start();
        fallbackSource->report(first, 1, 20, -1, -1);
        fallbackSource->report(second, 2, 20, -1, 0);
        fallbackSource->report(first, 3, 20, -1, -1);
        QCOMPARE(fallback.movingTime(), 2.0);
    }
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackSource->epoch = fallbackEpoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QCOMPARE(fallback.movingTime(), 2.0);
        fallback.start();
        fallbackSource->report(second, 4, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 2.0); // Resuming begins a new segment.
        fallbackSource->report(first, 5, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 3.0);
        fallbackSource->report(second, 6, 20, -1, 2);
        fallbackSource->report(first, 7, 20, -1, 0);
        fallbackSource->report(second, 8, 20, -1, -1);
        QCOMPARE(fallback.movingTime(), 4.0);
    }
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackSource->epoch = fallbackEpoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QCOMPARE(fallback.movingTime(), 4.0);
        fallback.start();
        fallbackSource->report(first, 9, 20, -1, 0);
        fallbackSource->report(second, 10, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 4.0);
    }

    const auto elevationDatabase = directory.filePath(QStringLiteral("elevation.sqlite"));
    const auto missingSpeedDatabase = directory.filePath(QStringLiteral("slope-missing-speed.sqlite"));
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, missingSpeedDatabase, &settings, &profiles);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        for (int i = 0; i < 5; ++i)
            source->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 0, 100 + 10 * i);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100);
        source->report(QPointF(0.005, 0), 6, 20, -1, 2, 150);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100); // Cached earlier derived maximum.
    }
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, missingSpeedDatabase, &settings, &profiles);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100);
        recorder.discard();
        QCOMPARE(recorder.lastUphillMaximumSpeed(), 0.0);
    }
    {
        auto *noiseSource = new TestPositionSource;
        MapLocation noiseLocation(noiseSource);
        TrackRecorder noise(tracks, noiseLocation, directory.filePath(QStringLiteral("noise.sqlite")), &settings, &profiles);
        QVERIFY(noise.setOptions(0, 0, 0, 0));
        noise.start();
        const double heights[] = {100, 101, 100, 101, 100};
        for (int i = 0; i < 5; ++i)
            noiseSource->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 2, heights[i]);
        QCOMPARE(noise.ascent(), 0.0);
        QCOMPARE(noise.descent(), 0.0);
    }
    {
        auto *elevationSource = new TestPositionSource;
        MapLocation elevationLocation(elevationSource);
        TrackRecorder elevation(tracks, elevationLocation, elevationDatabase, &settings, &profiles);
        QVERIFY(elevation.setOptions(0, 0, 0, 0));
        elevation.start();
        for (int i = 0; i < 5; ++i)
            elevationSource->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 2, 100 + 10 * i);
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 0.0);
        QCOMPARE(elevation.lastUphillMovingTime(), 4.0);
        elevationSource->report(QPointF(0.005, 0), 6, 20, -1, 2, 139);
        QVERIFY(elevation.ascent() >= 40.0); // Android retains the greatest observed value.
        QCOMPARE(elevation.lastUphillMovingTime(), 5.0);
        elevation.pause();
        elevation.start();
        for (int i = 0; i < 5; ++i)
            elevationSource->report(QPointF(0.01 + 0.001 * i, 0), i + 7, 20, -1, 2, 100 - 10 * i);
        QCOMPARE(elevation.descent(), 40.0);
        elevationSource->report(QPointF(0.015, 0), 12, 20, -1, 2,
                                std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 40.0);
    }
    {
        auto *elevationSource = new TestPositionSource;
        MapLocation elevationLocation(elevationSource);
        TrackRecorder elevation(tracks, elevationLocation, elevationDatabase, &settings, &profiles);
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 40.0);
        QVERIFY(elevation.lastUphillSlope() > 0);
        QVERIFY(elevation.lastDownhillSlope() > 0);
        QCOMPARE(elevation.lastUphillMovingTime(), 5.0);
        QCOMPARE(elevation.lastDownhillMovingTime(), 4.0);
        QCOMPARE(elevation.lastUphillMaximumSpeed(), 2.0);
        QCOMPARE(elevation.lastDownhillMaximumSpeed(), 2.0);
        QVERIFY(elevation.lastUphillAverageSpeed() > 0);
        elevation.discard();
        QCOMPARE(elevation.ascent(), 0.0);
        QCOMPARE(elevation.descent(), 0.0);
        QCOMPARE(elevation.lastUphillSlope(), 0);
        QCOMPARE(elevation.lastDownhillSlope(), 0);
    }
}

void MapViewTest::normalizesRecordedFixTimestamps()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto databasePath = directory.filePath(QStringLiteral("recording.sqlite"));
    const auto now = QDateTime::currentDateTimeUtc();
    constexpr qint64 limit = 28LL * 24 * 60 * 60 * 1000;
    for (const int sign : {-1, 1}) {
        const auto inside = now.addMSecs(sign * (limit - 1));
        QCOMPARE(TrackRecorder::recordingTimestamp(inside, now), inside);
        QCOMPARE(TrackRecorder::recordingTimestamp(now.addMSecs(sign * limit), now), now);
        QCOMPARE(TrackRecorder::recordingTimestamp(now.addMSecs(sign * (limit + 1)), now), now);
    }
    // The location guard rejects a far-future callback without poisoning the next fix.
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("source-path.sqlite")));
        recorder.start();
        const auto report = [source](const QDateTime &time, double longitude) {
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, longitude), time);
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit source->positionUpdated(fix);
        };
        report(now.addDays(29), 24.160547);
        QCOMPARE(recorder.pointCount(), 0);
        report(QDateTime::currentDateTimeUtc(), 24.160547);
        QCOMPARE(recorder.pointCount(), 1);
        const auto timestamp = recorder.recordedPositions().first().timestamp();
        QVERIFY(timestamp >= now && timestamp <= QDateTime::currentDateTimeUtc());
    }
    // A stale provider sample is eligible for recording, but must not rewind the map.
    const auto stalePath = directory.filePath(QStringLiteral("stale-provider.sqlite"));
    const QGeoCoordinate stalePoint(56.92607, 24.159547);
    QDateTime storedTime;
    {
        auto *source = new TestPositionSource;
        source->cached = QGeoPositionInfo(QGeoCoordinate(56.92, 24.15), now);
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, stalePath);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        QCOMPARE(recorder.pointCount(), 0);
        const auto before = QDateTime::currentDateTimeUtc();
        emit source->positionUpdated(QGeoPositionInfo(stalePoint, now.addDays(-29)));
        QCOMPARE(location.fix(), source->cached);
        QCOMPARE(recorder.pointCount(), 1);
        storedTime = recorder.recordedPositions().first().timestamp();
        QVERIFY(storedTime >= before && storedTime <= QDateTime::currentDateTimeUtc());
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, stalePath);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 1);
        QCOMPARE(recorder.recordedPositions().first().timestamp(), storedTime);
        QCOMPARE(recorder.recordedPositions().first().coordinate(), stalePoint);
    }
    // Exercise the recorder's future fallback independently of the location guard.
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("future.sqlite")));
        recorder.start();
        QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), now.addDays(29));
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
        emit location.recordingFix(fix);
        QCOMPARE(recorder.pointCount(), 1);
        const auto timestamp = recorder.recordedPositions().first().timestamp();
        QVERIFY(timestamp >= now && timestamp <= QDateTime::currentDateTimeUtc());
    }
    QDateTime normalized;
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, databasePath);
        recorder.start();
        QVERIFY(recorder.error().isEmpty());
        const auto emitFix = [&location](const QDateTime &time) {
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), time);
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit location.recordingFix(fix);
        };
        // This bypasses MapLocation ordering to isolate the recorder.
        emitFix(now.addDays(-29));
        QCOMPARE(recorder.pointCount(), 1);
        normalized = recorder.recordedPositions().first().timestamp();
        QVERIFY(normalized >= now && normalized <= QDateTime::currentDateTimeUtc());
        emitFix(normalized.addSecs(10));
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.duration(), 10.0);
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, databasePath);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.recordedPositions().first().timestamp(), normalized);
        QCOMPARE(recorder.recordedPositions().last().timestamp(), normalized.addSecs(10));
    }
    const auto failingPath = directory.filePath(QStringLiteral("failing-recording.sqlite"));
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, failingPath);
        recorder.start();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("reject-normalized-fix"));
            db.setDatabaseName(failingPath);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_fix BEFORE INSERT ON fixes "
                                              "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), now.addDays(-29));
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit location.recordingFix(fix);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 0);
            QVERIFY(!recorder.error().isEmpty());
            QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM fixes")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 0);
            query.finish();
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_fix")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("reject-normalized-fix"));
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, failingPath);
        QCOMPARE(recorder.pointCount(), 0);
        QCOMPARE(recorder.state(), TrackRecorder::Idle);
    }
}

void MapViewTest::preservesRecordingBoundaryDuringSimulatedSleep()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QPointF first(24.159547, 56.92607);
    // A queued GPX simulation update during sleep must not consume the
    // persisted suspend boundary or add a point to the recording.
    {
        const auto sleepDb = directory.filePath(QStringLiteral("simulation-sleep.sqlite"));
        Tracks tracks(directory.filePath(QStringLiteral("simulation-sleep-tracks")));
        const auto epoch = QDateTime::currentDateTimeUtc().addSecs(-10);
        const auto fix = [&](int seconds) {
            return QGeoPositionInfo(QGeoCoordinate(first.y(), first.x()), epoch.addSecs(seconds));
        };
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(1));
            QCOMPARE(recorder.pointCount(), 1);
            location.prepareForSleep(true);
            QVERIFY(recorder.segmentPending());
            location.setSimulatedFix(fix(2));
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(3));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(!recorder.segmentPending());
            QCOMPARE(recorder.duration(), 0.0);
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QCOMPARE(recorder.pointCount(), 2);
            QCOMPARE(recorder.duration(), 0.0);
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("simulation-wake.sqlite")));
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(1));
            location.prepareForSleep(true);
            location.setSimulatedFix(fix(2));
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
            location.prepareForSleep(false);
            location.setSimulatedFix(fix(3));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(!recorder.segmentPending());
            QCOMPARE(recorder.duration(), 0.0);
        }
    }
}

void MapViewTest::recoversUnfinishedTrack()
{
    // Fail sqlite3_step on the second row, after a valid prefix has been read.
    for (const auto &table : {QStringLiteral("fixes"), QStringLiteral("waypoints")}) {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        const auto path = storage.filePath(QStringLiteral("recording.sqlite"));
        Tracks tracks(storage.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        {
            TrackRecorder empty(tracks, location, path);
            QVERIFY(empty.error().isEmpty());
        }
        const auto connection = QStringLiteral("partial-draft-") + table;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) VALUES"
                                              "(1000,0,56,24,'Trip','trip'),(2000,0,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("INSERT INTO waypoints(id,time,latitude,longitude,track_name,stem) VALUES"
                                              "(1,1000,56,24,'Trip','trip'),(2,2000,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE %1 RENAME TO stored").arg(table)));
            const auto key = table == QStringLiteral("fixes") ? QStringLiteral("time") : QStringLiteral("id");
            QVERIFY(query.exec(QStringLiteral("CREATE VIEW %1 AS SELECT CASE WHEN latitude = 57 THEN"
                                              " abs(-9223372036854775808) ELSE latitude END AS latitude, stored.* FROM stored")
                                   .arg(table)));
            QVERIFY(query.exec(QStringLiteral("SELECT latitude FROM %1 ORDER BY %2").arg(table, key)));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toDouble(), 56.0);
            QVERIFY(!query.next());
            QVERIFY(query.lastError().isValid());
            query.finish();
            {
                TrackRecorder partial(tracks, location, path);
                const auto error = partial.error();
                QVERIFY(!error.isEmpty());
                QCOMPARE(partial.pointCount(), 0);
                QVERIFY(partial.waypoints().isEmpty());
                QVERIFY(!partial.canSave());
                QVERIFY(!partial.finish());
                QVERIFY(!partial.saveAndContinue());
                partial.discard();
                partial.start();
                QVERIFY(partial.setAutoSplit(!partial.autoSplit()));
                QCOMPARE(partial.state(), TrackRecorder::Idle);
                QCOMPARE(partial.error(), error);
            }
            QVERIFY(query.exec(QStringLiteral("DROP VIEW %1").arg(table)));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE stored RENAME TO %1").arg(table)));
        }
        QSqlDatabase::removeDatabase(connection);
        TrackRecorder restored(tracks, location, path);
        QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
        QCOMPARE(restored.pointCount(), 2);
        QCOMPARE(restored.waypoints().size(), 2);
        QVERIFY(restored.canSave());
    }
    // Fail the final step after all expected fixes, or after one explicit break.
    // Neither partial read may publish a GPX or consume the draft.
    for (const auto &table : {QStringLiteral("fixes"), QStringLiteral("explicit_breaks")}) {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        const auto path = storage.filePath(QStringLiteral("recording.sqlite"));
        Tracks tracks(storage.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        {
            TrackRecorder empty(tracks, location, path);
            QVERIFY(empty.error().isEmpty());
        }
        const auto connection = QStringLiteral("save-boundaries-") + table;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) VALUES"
                                              "(1000,0,56,24,'Trip','trip'),(2000,0,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("INSERT INTO explicit_breaks VALUES (1000,1500),(2000,2500)")));
            if (table == QStringLiteral("fixes")) {
                QVERIFY(query.exec(QStringLiteral("ALTER TABLE segment_break RENAME TO saved_segment")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW segment_break AS SELECT 1 AS id,"
                                                  " abs(-9223372036854775808) AS time")));
                {
                    TrackRecorder failed(tracks, location, path);
                    QVERIFY(!failed.error().isEmpty());
                    QCOMPARE(failed.pointCount(), 0);
                    QVERIFY(!failed.canSave());
                }
                QVERIFY(query.exec(QStringLiteral("DROP VIEW segment_break")));
                QVERIFY(query.exec(QStringLiteral("ALTER TABLE saved_segment RENAME TO segment_break")));
            }
            TrackRecorder recorder(tracks, location, path);
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE %1 RENAME TO stored").arg(table)));
            const bool fixes = table == QStringLiteral("fixes");
            if (fixes) {
                QVERIFY(query.exec(QStringLiteral("INSERT INTO stored(time,segment,latitude,longitude,name,stem) "
                                                  "VALUES(3000,0,58,26,'Fault','fault')")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW fixes AS SELECT * FROM stored "
                    "WHERE CASE WHEN time = 3000 THEN abs(-9223372036854775808) ELSE 1 END")));
            } else {
                QVERIFY(query.exec(QStringLiteral("CREATE INDEX by_marker ON stored(marker_time)")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW explicit_breaks AS SELECT * FROM stored INDEXED BY by_marker "
                    "WHERE CASE WHEN after_fix = 2000 THEN abs(-9223372036854775808) ELSE 1 END")));
            }
            QVERIFY(query.exec(fixes ? QStringLiteral("SELECT time, segment, boundary_known FROM fixes ORDER BY time")
                                     : QStringLiteral("SELECT marker_time FROM explicit_breaks ORDER BY marker_time")));
            QVERIFY(query.next());
            if (fixes)
                QVERIFY(query.next());
            QVERIFY(!query.next());
            QVERIFY(query.lastError().isValid());
            query.finish();
            QVERIFY(!recorder.finish());
            QVERIFY(!recorder.error().isEmpty());
            QCOMPARE(tracks.rowCount(), 0);
            QVERIFY(QDir(storage.filePath(QStringLiteral("tracks"))).entryList({QStringLiteral("*.gpx")}, QDir::Files).isEmpty());
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.canSave());
            QVERIFY(query.exec(QStringLiteral("DROP VIEW %1").arg(table)));
            if (fixes)
                QVERIFY(query.exec(QStringLiteral("DELETE FROM stored WHERE time = 3000")));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE stored RENAME TO %1").arg(table)));
            QVERIFY(query.exec(QStringLiteral("SELECT (SELECT count(*) FROM fixes), (SELECT count(*) FROM explicit_breaks)")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 2);
            QCOMPARE(query.value(1).toInt(), 2);
            query.finish();
            QVERIFY2(recorder.finish(), qPrintable(recorder.error()));
            QCOMPARE(tracks.rowCount(), 1);
            QCOMPARE(recorder.pointCount(), 0);
        }
        QSqlDatabase::removeDatabase(connection);
    }
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Both old and newly written boundaries refer to the timestamp identity,
    // including across an additive schema upgrade and repeated reopen.
    {
        const auto identityDb = directory.filePath(QStringLiteral("legacy-identity.sqlite"));
        const auto epoch = QDateTime::currentDateTimeUtc().addSecs(-20);
        const auto firstTime = epoch.toMSecsSinceEpoch();
        const auto lastTime = epoch.addSecs(1).toMSecsSinceEpoch();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("identity-seed"));
            db.setDatabaseName(identityDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TABLE fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
                " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL, speed REAL,"
                " name TEXT NOT NULL, stem TEXT NOT NULL)")));
            query.prepare(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) "
                                         "VALUES (?,0,56,24,'Trip','trip'),(?,1,57,25,'Trip','trip')"));
            query.addBindValue(firstTime);
            query.addBindValue(lastTime);
            QVERIFY(query.exec());
            QVERIFY(query.exec(QStringLiteral("CREATE TABLE explicit_breaks (after_fix INTEGER PRIMARY KEY, marker_time INTEGER NOT NULL)")));
            query.prepare(QStringLiteral("INSERT INTO explicit_breaks VALUES (?,?)"));
            query.addBindValue(firstTime);
            query.addBindValue(firstTime + 500);
            QVERIFY(query.exec());
            QVERIFY(query.exec(QStringLiteral("CREATE TABLE segment_break (id INTEGER PRIMARY KEY CHECK (id = 1), time INTEGER NOT NULL)")));
            query.prepare(QStringLiteral("INSERT INTO segment_break VALUES (1,?)"));
            query.addBindValue(lastTime);
            QVERIFY(query.exec());
        }
        QSqlDatabase::removeDatabase(QStringLiteral("identity-seed"));
        Tracks identityTracks(directory.filePath(QStringLiteral("identity-tracks")));
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(identityTracks, location, identityDb);
            QVERIFY2(recorder.error().isEmpty(), qPrintable(recorder.error()));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            source->report(QPointF(26, 58), 2);
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(!recorder.segmentPending());
            QVERIFY(recorder.startNewSegment());
        }
        for (int pass = 0; pass < 2; ++pass) {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(identityTracks, location, identityDb);
            QVERIFY2(recorder.error().isEmpty(), qPrintable(recorder.error()));
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(recorder.segmentPending());
            const auto positions = recorder.recordedPositions();
            QCOMPARE(positions.at(0).timestamp().toMSecsSinceEpoch(), firstTime);
            QCOMPARE(positions.at(1).timestamp().toMSecsSinceEpoch(), lastTime);
            QCOMPARE(positions.at(2).timestamp().toMSecsSinceEpoch(), epoch.addSecs(2).toMSecsSinceEpoch());
        }
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("identity-check"));
            db.setDatabaseName(identityDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT after_fix FROM explicit_breaks ORDER BY after_fix")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), firstTime);
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), epoch.addSecs(2).toMSecsSinceEpoch());
            QVERIFY(!query.next());
            QVERIFY(query.exec(QStringLiteral("SELECT time FROM segment_break")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), epoch.addSecs(2).toMSecsSinceEpoch());
        }
        QSqlDatabase::removeDatabase(QStringLiteral("identity-check"));
    }
    // Populate the old schema before any additive columns or marker tables exist.
    const auto legacyDb = directory.filePath(QStringLiteral("legacy-populated.sqlite"));
    {
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-populated"));
        legacy.setDatabaseName(legacyDb);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
            " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL, speed REAL,"
            " name TEXT NOT NULL, stem TEXT NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes VALUES"
            " (1000,0,56.9,24.1,10,5,2,'Old trip','old-trip'),"
            " (2000,1,57.0,24.2,NULL,NULL,NULL,'Old trip','old-trip')")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE waypoints (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " time INTEGER NOT NULL, latitude REAL NOT NULL, longitude REAL NOT NULL,"
            " name TEXT, category TEXT, description TEXT, track_name TEXT NOT NULL, stem TEXT NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO waypoints VALUES"
            " (7,1500,56.95,24.15,'Old point','Category','Description','Old trip','old-trip')")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-populated"));
    for (int pass = 0; pass < 2; ++pass) {
        Tracks legacyTracks(directory.filePath(QStringLiteral("legacy-populated-tracks")));
        MapLocation legacyLocation(new TestPositionSource);
        TrackRecorder legacy(legacyTracks, legacyLocation, legacyDb);
        QVERIFY2(legacy.error().isEmpty(), qPrintable(legacy.error()));
        QCOMPARE(legacy.state(), TrackRecorder::Paused);
        QCOMPARE(legacy.pointCount(), 2);
        QVERIFY(!legacy.segmentPending());
        const auto positions = legacy.recordedPositions();
        QCOMPARE(positions.size(), 2);
        QCOMPARE(positions.at(0).timestamp().toMSecsSinceEpoch(), qint64(1000));
        QCOMPARE(positions.at(0).coordinate().latitude(), 56.9);
        QCOMPARE(positions.at(0).coordinate().altitude(), 10.0);
        QCOMPARE(positions.at(0).attribute(QGeoPositionInfo::GroundSpeed), 2.0);
        QCOMPARE(positions.at(1).timestamp().toMSecsSinceEpoch(), qint64(2000));
        QVERIFY(!positions.at(1).hasAttribute(QGeoPositionInfo::GroundSpeed));
        QCOMPARE(legacy.waypoints().size(), 1);
        const auto waypoint = legacy.waypoints().first().toMap();
        QCOMPARE(waypoint.value(QStringLiteral("id")).toLongLong(), qint64(7));
        QCOMPARE(waypoint.value(QStringLiteral("location")).toPointF(), QPointF(24.15, 56.95));
        QCOMPARE(waypoint.value(QStringLiteral("name")).toString(), QStringLiteral("Old point"));
        QCOMPARE(waypoint.value(QStringLiteral("category")).toString(), QStringLiteral("Category"));
        QCOMPARE(waypoint.value(QStringLiteral("description")).toString(), QStringLiteral("Description"));
    }
    {
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-populated-check"));
        legacy.setDatabaseName(legacyDb);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("SELECT time,segment,name,stem,heart_rate,boundary_known,"
            "sensor_speed,sensor_cadence,sensor_distance FROM fixes ORDER BY time")));
        for (int row = 0; row < 2; ++row) {
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), qint64((row + 1) * 1000));
            QCOMPARE(query.value(1).toInt(), row);
            QCOMPARE(query.value(2).toString(), QStringLiteral("Old trip"));
            QCOMPARE(query.value(3).toString(), QStringLiteral("old-trip"));
            QVERIFY(query.isNull(4));
            QCOMPARE(query.value(5).toInt(), 0);
            QVERIFY(query.isNull(6));
            QVERIFY(query.isNull(7));
            QVERIFY(query.isNull(8));
        }
        QVERIFY(!query.next());
        QVERIFY(query.exec(QStringLiteral("SELECT id,name,category,description,track_name,stem,"
            "color,icon,background,address FROM waypoints")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 7);
        QCOMPARE(query.value(1).toString(), QStringLiteral("Old point"));
        QCOMPARE(query.value(2).toString(), QStringLiteral("Category"));
        QCOMPARE(query.value(3).toString(), QStringLiteral("Description"));
        QCOMPARE(query.value(4).toString(), QStringLiteral("Old trip"));
        QCOMPARE(query.value(5).toString(), QStringLiteral("old-trip"));
        for (int column = 6; column < 10; ++column)
            QVERIFY(query.isNull(column));
        QVERIFY(!query.next());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-populated-check"));
    const auto path = directory.filePath(QStringLiteral("tracks"));
    const auto db = directory.filePath(QStringLiteral("recording.sqlite"));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    {
        // Resume must not leave the first boundary write behind if the second fails.
        const auto boundaryDb = directory.filePath(QStringLiteral("boundary-retry.sqlite"));
        Tracks boundaryTracks(directory.filePath(QStringLiteral("boundary-retry-tracks")));
        QDateTime epoch;
        {
            auto *source = new TestPositionSource;
            epoch = source->epoch;
            MapLocation boundaryLocation(source);
            TrackRecorder boundary(boundaryTracks, boundaryLocation, boundaryDb);
            QVERIFY(boundary.setOptions(0, 0, 0, 0));
            boundary.start();
            source->report(first, 1);
            source->report(second, 2);
            QCOMPARE(boundary.pointCount(), 2);
            boundary.pause();
            {
                auto connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("boundary-inject"));
                connection.setDatabaseName(boundaryDb);
                QVERIFY(connection.open());
                QSqlQuery query(connection);
                QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_boundary BEFORE INSERT ON segment_break "
                                                 "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            }
            QSqlDatabase::removeDatabase(QStringLiteral("boundary-inject"));
            boundary.start();
            QCOMPARE(boundary.state(), TrackRecorder::Paused);
            QVERIFY(!boundary.segmentPending());
            QVERIFY(!boundary.error().isEmpty());
            QCOMPARE(boundary.pointCount(), 2);
            {
                auto connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("boundary-check"));
                connection.setDatabaseName(boundaryDb);
                QVERIFY(connection.open());
                QSqlQuery query(connection);
                QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM explicit_breaks")));
                QVERIFY(query.next());
                QCOMPARE(query.value(0).toInt(), 0);
                QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM segment_break")));
                QVERIFY(query.next());
                QCOMPARE(query.value(0).toInt(), 0);
                QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_boundary")));
            }
            QSqlDatabase::removeDatabase(QStringLiteral("boundary-check"));
            boundary.start();
            QCOMPARE(boundary.state(), TrackRecorder::Recording);
            QVERIFY(boundary.segmentPending());
            QVERIFY(boundary.error().isEmpty());
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation boundaryLocation(source);
            TrackRecorder boundary(boundaryTracks, boundaryLocation, boundaryDb);
            QCOMPARE(boundary.state(), TrackRecorder::Paused);
            QCOMPARE(boundary.pointCount(), 2);
            QVERIFY(boundary.segmentPending());
            QVERIFY(boundary.setOptions(0, 0, 0, 0));
            boundary.start();
            source->report(first, 3);
            source->report(second, 4);
            QVERIFY(!boundary.segmentPending());
            QCOMPARE(boundary.pointCount(), 4);
            QCOMPARE(boundary.visibleSegments().size(), 2);
        }
    }
    {
        const auto interruptedDb = directory.filePath(QStringLiteral("interrupted.sqlite"));
        Tracks tracks(directory.filePath(QStringLiteral("interrupted-tracks")));
        {
            auto *source = new TestPositionSource;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, interruptedDb);
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            QCOMPARE(source->starts, 1);
            source->report(first, 1);
            source->report(second, 2);
            QCOMPARE(recorder.pointCount(), 2);
            emit source->errorOccurred(QGeoPositionInfoSource::UpdateTimeoutError);
            QCOMPARE(recorder.state(), TrackRecorder::Recording);
            emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            source->report(first, 3);
            QCOMPARE(recorder.pointCount(), 2);
            recorder.start();
            QCOMPARE(recorder.state(), TrackRecorder::Recording);
            QCOMPARE(source->starts, 2);
            QVERIFY(recorder.segmentPending());
            source->report(first, 4);
            source->report(second, 5);
            QCOMPARE(recorder.pointCount(), 4);
            QCOMPARE(recorder.visibleSegments().size(), 2);
        }
        MapLocation location(new TestPositionSource);
        TrackRecorder restored(tracks, location, interruptedDb);
        QCOMPARE(restored.state(), TrackRecorder::Paused);
        QCOMPARE(restored.pointCount(), 4);
        QCOMPARE(restored.visibleSegments().size(), 2);
    }
    {
        Tracks tracks(path);
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, db);
        recorder.start();
        QVERIFY(recorder.error().isEmpty());
        source->report(first, 1);
        source->report(second, 8);
        location.prepareForSleep(true);
        source->report(first, 10);
        QCOMPARE(recorder.pointCount(), 2);
        location.prepareForSleep(false);
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        source->report(second, 15);
        source->report(first, 22);
        QCOMPARE(recorder.visibleSegments().size(), 2);

        TrackRecorder concurrent(tracks, location, db);
        QVERIFY(!concurrent.error().isEmpty());
        concurrent.start();
        QCOMPARE(concurrent.state(), TrackRecorder::Idle);
    }
    {
        Tracks tracks(path);
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, db);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 4);
        QCOMPARE(recorder.visibleSegments().size(), 2);
        QFile obstruction(path);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        recorder.start();
        QVERIFY(!recorder.saveAndContinue());
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        QCOMPARE(recorder.pointCount(), 4);
        QVERIFY(!recorder.finish());
        QCOMPARE(recorder.pointCount(), 4);
        QCOMPARE(tracks.rowCount(), 0);
        QVERIFY(obstruction.remove());
        QVERIFY(recorder.finish());
        // These synthetic fixes predate the wall-clock resume marker.
        // Android reconstructs in timestamp order, so the trailing marker
        // does not split the already recorded fixes.
        QCOMPARE(tracks.visibleSegments().size(), 1);
    }
    Tracks tracks(path);
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, db);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
QCOMPARE(recorder.pointCount(), 0);
QCOMPARE(tracks.rowCount(), 1);

    // A short pause is still a segment break, including across another restart.
    const auto pauseDb = directory.filePath(QStringLiteral("pause.sqlite"));
    const auto pausePath = directory.filePath(QStringLiteral("pause-tracks"));
    Tracks pauseTracks(pausePath);
    QDateTime pauseEpoch;
    {
        auto *source = new TestPositionSource;
        pauseEpoch = source->epoch;
        MapLocation pausedLocation(source);
        TrackRecorder paused(pauseTracks, pausedLocation, pauseDb);
        QVERIFY(paused.setOptions(0, 0, 0, 0));
        paused.start();
        source->report(first, 1);
        source->report(second, 2);
        const double distance = paused.distance();
        paused.pause();
        paused.start();
        QVERIFY(paused.segmentPending());
        source->report(first, 2); // An old fix must not consume the boundary.
        QVERIFY(paused.segmentPending());
        source->report(first, 3);
        QCOMPARE(paused.distance(), distance);
        QCOMPARE(paused.duration(), 1.0);
        source->report(second, 4);
        QCOMPARE(paused.visibleSegments().size(), 2);
        paused.pause();
        paused.start();
        QVERIFY(paused.segmentPending());
    }
    {
        auto *source = new TestPositionSource;
        source->epoch = pauseEpoch;
        MapLocation resumedLocation(source);
        TrackRecorder resumed(pauseTracks, resumedLocation, pauseDb);
        QVERIFY(resumed.segmentPending());
        QVERIFY(resumed.setOptions(0, 0, 0, 0));
        resumed.start();
        source->report(first, 5);
        QVERIFY(!resumed.segmentPending());
        QCOMPARE(resumed.duration(), 2.0);
        source->report(second, 185); // Exactly three minutes remains connected.
        QCOMPARE(resumed.duration(), 182.0);
        source->report(first, 366); // More than three minutes starts a segment.
        QCOMPARE(resumed.duration(), 182.0);
        source->report(second, 367);
        QCOMPARE(resumed.visibleSegments().size(), 4);
        QVERIFY(resumed.finish());
    }
    const auto pauseFiles = QDir(pausePath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(pauseFiles.size(), 1);
    const auto pauseSaved = OsmAnd::GpxDocument::loadFrom(QDir(pausePath).filePath(pauseFiles.first()));
    QVERIFY(pauseSaved);
    // Both resume markers were recorded after the synthetic fix timestamps;
    // the 180/181-second gaps are below Android's six-minute export threshold.
    QCOMPARE(pauseSaved->tracks.first()->segments.size(), 1);

    // Android permits saving a draft containing a single fix, even after restart.
    const auto singlePath = directory.filePath(QStringLiteral("single-tracks"));
    const auto singleDb = directory.filePath(QStringLiteral("single.sqlite"));
    Tracks singleTracks(singlePath);
    {
        auto *source = new TestPositionSource;
        MapLocation singleLocation(source);
        TrackRecorder single(singleTracks, singleLocation, singleDb);
        single.start();
        QVERIFY(!single.canSave());
        QVERIFY(!single.finish());
        source->report(first, 1);
        QCOMPARE(single.pointCount(), 1);
        QVERIFY(single.canSave());
    }
    {
        MapLocation singleLocation(new TestPositionSource);
        TrackRecorder single(singleTracks, singleLocation, singleDb);
        QCOMPARE(single.state(), TrackRecorder::Paused);
        QVERIFY(single.canSave());
        QVERIFY2(single.finish(), qPrintable(single.error()));
    }
    const auto singleFiles = QDir(singlePath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(singleFiles.size(), 1);
    const auto singleSaved = OsmAnd::GpxDocument::loadFrom(QDir(singlePath).filePath(singleFiles.first()));
    QVERIFY(singleSaved);
    QCOMPARE(singleSaved->tracks.first()->segments.first()->points.size(), 1);

    // A failed later date must leave the entire draft available for retry,
    // without creating a second copy of the already published first date.
    const auto datedPath = directory.filePath(QStringLiteral("dated-tracks"));
    const auto datedDb = directory.filePath(QStringLiteral("dated.sqlite"));
    Tracks datedTracks(datedPath);
    const auto now = QDateTime::currentDateTime();
    const auto firstDate = now.date().addDays(-1);
    const auto secondDate = now.date();
    const QDateTime firstTime(firstDate, QTime(12, 0), QTimeZone::LocalTime);
    QVERIFY(firstDate != secondDate);
    QString stem;
    {
        MapLocation datedLocation(new TestPositionSource);
        TrackRecorder dated(datedTracks, datedLocation, datedDb);
        QVERIFY(dated.setOptions(0, 0, 0, 0));
        dated.start();
        // Historical GPX playback is recordable without treating old device
        // positions as fresh. Keep the first two points one second apart.
        datedLocation.beginSimulation(MapLocation::SimulationSource::Gpx);
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(first.y(), first.x()), firstTime));
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(second.y(), second.x()), firstTime.addSecs(1)));
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(first.y(), first.x()), now));
        QCOMPARE(dated.pointCount(), 3);
        {
            auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("dated-inspection"));
            inspection.setDatabaseName(datedDb);
            QVERIFY(inspection.open());
            QSqlQuery query(inspection);
            QVERIFY(query.exec(QStringLiteral("SELECT stem FROM fixes LIMIT 1")));
            QVERIFY(query.next());
            stem = query.value(0).toString();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("dated-inspection"));
        const auto blockedName = stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
        QVERIFY(QDir().mkpath(QDir(datedPath).filePath(blockedName)));
        QVERIFY(!dated.finish());
        QCOMPARE(dated.pointCount(), 3);
        QCOMPARE(QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files).size(), 1);
    }
    const auto blockedName = stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().rmdir(QDir(datedPath).filePath(blockedName)));
    {
        MapLocation recoveredLocation(new TestPositionSource);
        TrackRecorder recovered(datedTracks, recoveredLocation, datedDb);
        QCOMPARE(recovered.state(), TrackRecorder::Paused);
        QCOMPARE(recovered.pointCount(), 3);
        QVERIFY2(recovered.finish(), qPrintable(recovered.error()));
    }
    const auto datedFiles = QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(datedFiles.size(), 2);
    const auto dayOne = OsmAnd::GpxDocument::loadFrom(QDir(datedPath).filePath(
        stem + QLatin1Char('_') + firstDate.toString(Qt::ISODate) + QStringLiteral(".gpx")));
    const auto dayTwo = OsmAnd::GpxDocument::loadFrom(QDir(datedPath).filePath(
        stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx")));
    QVERIFY(dayOne && dayTwo);
    QCOMPARE(dayOne->tracks.first()->segments.first()->points.size(), 2);
    QCOMPARE(dayTwo->tracks.first()->segments.first()->points.size(), 1);

    // Publishing can succeed before clearing the SQLite draft fails. Roll back
    // all deletes and retry the same publication after restarting the recorder.
    const auto retryPath = directory.filePath(QStringLiteral("clear-retry-tracks"));
    const auto retryDb = directory.filePath(QStringLiteral("clear-retry.sqlite"));
    QStringList published;
    {
        Tracks retryTracks(retryPath);
        auto *source = new TestPositionSource;
        MapLocation retryLocation(source);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        retry.start();
        source->report(first, 1);
        QVERIFY(retry.startNewSegment());
        QVERIFY(retry.segmentPending());
        QVERIFY(retry.addWaypoint(second, QStringLiteral("Saved waypoint"), {}, {}));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-trigger"));
            db.setDatabaseName(retryDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_waypoint_delete BEFORE DELETE ON waypoints "
                                              "BEGIN SELECT RAISE(ABORT, 'blocked'); END")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-trigger"));
        QVERIFY(!retry.finish());
        QVERIFY(!retry.error().isEmpty());
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QCOMPARE(retry.waypoints().size(), 1);
        published = QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
        QCOMPARE(published.size(), 1);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-unblock"));
        db.setDatabaseName(retryDb);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM fixes")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM waypoints")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM explicit_breaks")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_waypoint_delete")));
        // Fail earlier on retry, after deleting fixes but before clearing the pending boundary.
        QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_segment_delete BEFORE DELETE ON segment_break "
                                          "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-unblock"));
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.state(), TrackRecorder::Paused);
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QCOMPARE(retry.waypoints().size(), 1);
        QVERIFY(!retry.finish());
        QCOMPARE(retry.state(), TrackRecorder::Paused);
        QVERIFY(!retry.error().isEmpty());
        QCOMPARE(QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files), published);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-segment"));
        db.setDatabaseName(retryDb);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM fixes), (SELECT COUNT(*) FROM segment_break)")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_segment_delete")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-segment"));
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QVERIFY2(retry.finish(), qPrintable(retry.error()));
        QCOMPARE(QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files), published);
        QCOMPARE(retryTracks.rowCount(), 1);
        const auto saved = OsmAnd::GpxDocument::loadFrom(QDir(retryPath).filePath(published.first()));
        QVERIFY(saved);
        QCOMPARE(saved->tracks.first()->segments.first()->points.size(), 1);
        QCOMPARE(saved->points.size(), 1);
        QCOMPARE(saved->points.first()->name, QStringLiteral("Saved waypoint"));
    }
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.state(), TrackRecorder::Idle);
        QCOMPARE(retry.pointCount(), 0);
        QVERIFY(!retry.segmentPending());
        QVERIFY(retry.waypoints().isEmpty());
    }
}

void MapViewTest::recoversRecordingWaypoints()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-waypoints"));
        legacy.setDatabaseName(database);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE waypoints (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " time INTEGER NOT NULL, latitude REAL NOT NULL, longitude REAL NOT NULL,"
            " name TEXT, category TEXT, description TEXT, track_name TEXT NOT NULL, stem TEXT NOT NULL,"
            " color TEXT, icon TEXT, background TEXT)")));
        legacy.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-waypoints"));
    MapLocation location(new TestPositionSource);
    const QPointF coordinate(24.159547, 56.92607);
    {
        QSettings blocked(directory.path(), QSettings::IniFormat);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("blocked.sqlite")), &blocked);
        QVERIFY(recorder.shown());
        recorder.setShown(false);
        QVERIFY(!recorder.error().isEmpty());
        QVERIFY(recorder.shown());
        QVERIFY(blocked.value(QStringLiteral("recording/shown")).toBool());
    }
    qint64 keep = 0;
    qint64 remove = 0;
    const auto oldTime = QDateTime::currentDateTimeUtc().addDays(-3).toMSecsSinceEpoch();
    QDateTime updatedTime;
    {
        TrackRecorder recorder(tracks, location, database, &settings);
        QVERIFY(recorder.shown());
        recorder.setShown(false);
        QVERIFY(!recorder.shown());
        QVERIFY(!recorder.addWaypoint(coordinate, {}, {}, {}));
        recorder.start();
        QVERIFY(!recorder.addWaypoint(QPointF(361, 57), {}, {}, {}));
        QVERIFY(!recorder.addWaypoint(coordinate, QStringLiteral("Invalid"), {}, {},
                                     {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
        QVERIFY(recorder.waypoints().isEmpty());
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("River"), {}, {},
                                     {{QStringLiteral("color"), QStringLiteral("#d00d0d")},
            {QStringLiteral("icon"), QStringLiteral("special_star")},
            {QStringLiteral("address"), QStringLiteral("Forest road")}}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("Duplicate location"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("photo.tmp"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral(".jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("photo%zz.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("a&\"<.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("a\t\n\r.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QString::fromUtf8("żółć 📷.jpg"), {}, {}));
        QVERIFY(recorder.canSave());
        QCOMPARE(recorder.pointCount(), 0);
        QCOMPARE(recorder.waypoints().size(), 8);
        keep = recorder.waypoints().first().toMap().value(QStringLiteral("id")).toLongLong();
        remove = recorder.waypoints().at(1).toMap().value(QStringLiteral("id")).toLongLong();
        QVERIFY(keep > 0 && remove > keep);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-old-time"));
        db.setDatabaseName(database);
        QVERIFY(db.open());
        QSqlQuery query(db);
        query.prepare(QStringLiteral("UPDATE waypoints SET time = ? WHERE id = ?"));
        query.addBindValue(oldTime);
        query.addBindValue(keep);
        QVERIFY(query.exec());
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("waypoint-old-time"));
    {
        TrackRecorder recorder(tracks, location, database, &settings);
        QVERIFY(!recorder.shown());
        recorder.setShown(true);
        QVERIFY(recorder.shown());
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QVERIFY(recorder.canSave());
        QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("color")).toString(),
                 QStringLiteral("#d00d0d"));
        QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("address")).toString(),
                 QStringLiteral("Forest road"));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-fail-update"));
            db.setDatabaseName(database);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_waypoint_update BEFORE UPDATE ON waypoints "
                                              "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            QVERIFY(!recorder.updateWaypoint(keep, QStringLiteral("Rejected"), {}, {}, {}));
            QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(),
                     QStringLiteral("River"));
            QVERIFY(!recorder.error().isEmpty());
            QVERIFY(query.exec(QStringLiteral("SELECT time, name FROM waypoints WHERE id = %1").arg(keep)));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), oldTime);
            QCOMPARE(query.value(1).toString(), QStringLiteral("River"));
            query.finish();
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_waypoint_update")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("waypoint-fail-update"));
        const auto beforeUpdate = QDateTime::currentDateTimeUtc();
        QVERIFY(recorder.updateWaypoint(keep, QStringLiteral("Crossing"), QStringLiteral("Hike"),
                                        QStringLiteral("Downstream"),
                                        {{QStringLiteral("background"), QStringLiteral("square")}}));
        const auto afterUpdate = QDateTime::currentDateTimeUtc();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-check-time"));
            db.setDatabaseName(database);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT time FROM waypoints WHERE id = %1").arg(keep)));
            QVERIFY(query.next());
            updatedTime = QDateTime::fromMSecsSinceEpoch(query.value(0).toLongLong(), Qt::UTC);
            QVERIFY(updatedTime >= beforeUpdate && updatedTime <= afterUpdate);
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("waypoint-check-time"));
        const auto photo = recorder.waypoints().at(2).toMap().value(QStringLiteral("id")).toLongLong();
        QVERIFY(recorder.updateWaypoint(photo, QStringLiteral("photo.jpg"), {}, {}, {}));
        QVERIFY(recorder.removeWaypoint(remove));
        QVERIFY(!recorder.removeWaypoint(remove));
    }
    {
        TrackRecorder recorder(tracks, location, database);
        QCOMPARE(recorder.waypoints().size(), 7);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QVERIFY2(recorder.finish(), qPrintable(recorder.error()));
        QCOMPARE(recorder.state(), TrackRecorder::Idle);
        QVERIFY(!recorder.canSave());
        QVERIFY(recorder.waypoints().isEmpty());
    }
    QCOMPARE(tracks.rowCount(), 1);
    const auto points = tracks.overview(0).value(QStringLiteral("waypoints")).toList();
    QCOMPARE(points.size(), 7);
    const auto pointIt = std::find_if(points.cbegin(), points.cend(), [](const auto &value) {
        return value.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Crossing");
    });
    QVERIFY(pointIt != points.cend());
    const auto point = pointIt->toMap();
    QCOMPARE(point.value(QStringLiteral("name")).toString(), QStringLiteral("Crossing"));
    QCOMPARE(point.value(QStringLiteral("category")).toString(), QStringLiteral("Hike"));
    QCOMPARE(point.value(QStringLiteral("description")).toString(), QStringLiteral("Downstream"));
    QCOMPARE(point.value(QStringLiteral("color")).toString(), QStringLiteral("#d00d0d"));
    QCOMPARE(point.value(QStringLiteral("icon")).toString(), QStringLiteral("special_star"));
    QCOMPARE(point.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QCOMPARE(point.value(QStringLiteral("location")).toPointF(), coordinate);
    QFile exported(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QVERIFY(tracks.fileName(0).endsWith(u'_' + updatedTime.toLocalTime().date().toString(Qt::ISODate)
                                      + QStringLiteral(".gpx")));
    const auto xml = exported.readAll();
    QVERIFY(exported.seek(0));
    const auto saved = OsmAnd::GpxDocument::loadFrom(exported);
    QVERIFY(saved);
    QCOMPARE(saved->points.size(), 7);
    const auto crossing = std::find_if(saved->points.cbegin(), saved->points.cend(), [](const auto &p) { return p->name == QStringLiteral("Crossing"); });
    QVERIFY(crossing != saved->points.cend());
    QCOMPARE((*crossing)->timestamp.toSecsSinceEpoch(), updatedTime.toSecsSinceEpoch());
    QCOMPARE((*crossing)->getValues().value(QStringLiteral("address")).toString(), QStringLiteral("Forest road"));
    QVERIFY(xml.contains("Forest road"));
    QVERIFY(xml.contains("<link href=\"photo.jpg\""));
    // Android writes the original name as the XML attribute, not a parsed URL.
    QVERIFY(xml.contains("<link href=\"photo%zz.jpg\""));
    QVERIFY(xml.contains("<link href=\"a&amp;&quot;&lt;.jpg\""));
    QXmlStreamReader xmlReader(xml);
    QStringList hrefs;
    while (!xmlReader.atEnd()) {
        xmlReader.readNext();
        if (xmlReader.isStartElement() && xmlReader.name() == u"link")
            hrefs.append(xmlReader.attributes().value(u"href").toString());
    }
    QVERIFY2(!xmlReader.hasError(), qPrintable(xmlReader.errorString()));
    QVERIFY(hrefs.contains(QStringLiteral("photo%zz.jpg")));
    QVERIFY(hrefs.contains(QStringLiteral("a&\"<.jpg")));
    QVERIFY(hrefs.contains(QStringLiteral("a\t\n\r.jpg")));
    QVERIFY(hrefs.contains(QString::fromUtf8("żółć 📷.jpg")));
    QVERIFY(!xml.contains("<link href=\".jpg\""));
    QVERIFY(!xml.contains("<link href=\"Crossing\""));
    TrackRecorder recorder(tracks, location, database);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    QVERIFY(recorder.waypoints().isEmpty());

    // Recording recovery retains creation order for UI, while export follows
    // Android's timestamp order, including equal and epoch-zero timestamps.
    const QTemporaryDir orderedDirectory;
    QVERIFY(orderedDirectory.isValid());
    Tracks orderedTracks(orderedDirectory.filePath(QStringLiteral("tracks")));
    const auto orderedDatabase = orderedDirectory.filePath(QStringLiteral("draft.sqlite"));
    const auto localZone = QTimeZone::systemTimeZone();
    const QDateTime firstTime(QDate(2025, 6, 10), QTime(12, 0), localZone);
    {
        TrackRecorder draft(orderedTracks, location, orderedDatabase);
        draft.start();
        for (const auto &name : {QStringLiteral("later"), QStringLiteral("first-tie"),
                                 QStringLiteral("second-tie"), QStringLiteral("zero")})
            QVERIFY(draft.addWaypoint(coordinate, name, {}, {}));
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-order"));
        db.setDatabaseName(orderedDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        const qint64 base = firstTime.toMSecsSinceEpoch();
        query.prepare(QStringLiteral("UPDATE waypoints SET time = CASE name "
                                     "WHEN 'later' THEN ? WHEN 'first-tie' THEN ? "
                                     "WHEN 'second-tie' THEN ? ELSE 0 END"));
        query.addBindValue(base + 10000);
        query.addBindValue(base);
        query.addBindValue(base);
        QVERIFY(query.exec());
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("waypoint-order"));
    {
        TrackRecorder draft(orderedTracks, location, orderedDatabase);
        const auto visible = draft.waypoints();
        QCOMPARE(visible.size(), 4);
        QCOMPARE(visible.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("later"));
        QCOMPARE(visible.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("first-tie"));
        QCOMPARE(visible.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("second-tie"));
        QCOMPARE(visible.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("zero"));
        QVERIFY2(draft.finish(), qPrintable(draft.error()));
    }
    QCOMPARE(orderedTracks.rowCount(), 2);
    const auto epochDate = QDateTime::fromMSecsSinceEpoch(0, localZone).date();
    QMap<QDate, QStringList> waypointsByDate;
    for (int i = 0; i < orderedTracks.rowCount(); ++i) {
        const auto fileName = orderedTracks.fileName(i);
        const auto date = QDate::fromString(QFileInfo(fileName).baseName().right(10), Qt::ISODate);
        QVERIFY(date.isValid());
        const auto document = OsmAnd::GpxDocument::loadFrom(
            orderedDirectory.filePath(QStringLiteral("tracks/") + fileName));
        QVERIFY(document);
        for (const auto &point : document->points)
            waypointsByDate[date].append(point->name);
    }
    QCOMPARE(waypointsByDate.value(epochDate), QStringList{QStringLiteral("zero")});
    QCOMPARE(waypointsByDate.value(firstTime.date()),
             (QStringList{QStringLiteral("first-tie"), QStringLiteral("second-tie"), QStringLiteral("later")}));
    {
    QSettings retrySettings(directory.filePath(QStringLiteral("retry.ini")), QSettings::IniFormat);
    TrackRecorder retry(tracks, location, directory.filePath(QStringLiteral("retry.sqlite")), &retrySettings);
    retry.start();
    const auto invalid = QStringLiteral("bad") + QChar(1) + QStringLiteral(".jpg");
    QVERIFY(retry.addWaypoint(coordinate, invalid, {}, {}));
    QVERIFY(!retry.finish());
    QVERIFY(!retry.error().isEmpty());
    QCOMPARE(retry.state(), TrackRecorder::Paused);
    QVERIFY(retry.canSave());
    QCOMPARE(retry.waypoints().size(), 1);
    QCOMPARE(tracks.rowCount(), 1);
    const auto id = retry.waypoints().first().toMap().value(QStringLiteral("id")).toLongLong();
    QVERIFY(retry.updateWaypoint(id, QStringLiteral("fixed.jpg"), {}, {}, {}));
    QVERIFY2(retry.finish(), qPrintable(retry.error()));
    QCOMPARE(tracks.rowCount(), 2);

    // A directory at the exact output path makes QSaveFile commit fail even
    // when the process has elevated permissions. Retrying retains the draft.
    const auto ioPath = directory.filePath(QStringLiteral("io-tracks"));
    const auto ioDb = directory.filePath(QStringLiteral("io.sqlite"));
    Tracks ioTracks(ioPath);
    TrackRecorder io(ioTracks, location, ioDb);
    io.start();
    QVERIFY(io.addWaypoint(coordinate, QStringLiteral("io%zz.jpg"), {}, {}));
    QString ioStem;
    QDate ioDate;
    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("io-waypoint-inspection"));
        inspection.setDatabaseName(ioDb);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT stem, time FROM waypoints LIMIT 1")));
        QVERIFY(query.next());
        ioStem = query.value(0).toString();
        ioDate = QDateTime::fromMSecsSinceEpoch(query.value(1).toLongLong()).toLocalTime().date();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("io-waypoint-inspection"));
    const auto ioName = ioStem + u'_' + ioDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().mkpath(QDir(ioPath).filePath(ioName)));
    QVERIFY(!io.finish());
    QVERIFY(!io.error().isEmpty());
    QVERIFY(io.canSave());
    QCOMPARE(io.waypoints().size(), 1);
    QCOMPARE(ioTracks.rowCount(), 0);
    QVERIFY(QDir().rmdir(QDir(ioPath).filePath(ioName)));
    QVERIFY2(io.finish(), qPrintable(io.error()));
    QCOMPARE(ioTracks.rowCount(), 1);

    // A later-date I/O failure must retain both raw links for a stable retry.
    const auto datedPath = directory.filePath(QStringLiteral("dated-link-tracks"));
    const auto datedDb = directory.filePath(QStringLiteral("dated-link.sqlite"));
    Tracks datedTracks(datedPath);
    {
        TrackRecorder dated(datedTracks, location, datedDb);
        dated.start();
        QVERIFY(dated.addWaypoint(coordinate, QStringLiteral("first%zz.jpg"), {}, {}));
        QVERIFY(dated.addWaypoint(coordinate, QStringLiteral("second&.jpg"), {}, {}));
    }
    const auto firstTime = QDateTime(QDate(2025, 1, 10), QTime(12, 0), Qt::LocalTime);
    const auto secondTime = firstTime.addDays(1);
    QString datedStem;
    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("dated-link-inspection"));
        inspection.setDatabaseName(datedDb);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT id, stem FROM waypoints ORDER BY id")));
        QVERIFY(query.next());
        const auto firstId = query.value(0).toLongLong();
        datedStem = query.value(1).toString();
        QVERIFY(query.next());
        const auto secondId = query.value(0).toLongLong();
        QSqlQuery update(inspection);
        QVERIFY(update.prepare(QStringLiteral("UPDATE waypoints SET time = ? WHERE id = ?")));
        update.addBindValue(firstTime.toMSecsSinceEpoch());
        update.addBindValue(firstId);
        QVERIFY(update.exec());
        update.bindValue(0, secondTime.toMSecsSinceEpoch());
        update.bindValue(1, secondId);
        QVERIFY(update.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("dated-link-inspection"));
    const auto firstName = datedStem + u'_' + firstTime.date().toString(Qt::ISODate) + QStringLiteral(".gpx");
    const auto secondName = datedStem + u'_' + secondTime.date().toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().mkpath(QDir(datedPath).filePath(secondName)));
    {
        TrackRecorder dated(datedTracks, location, datedDb);
        QCOMPARE(dated.waypoints().size(), 2);
        QVERIFY(!dated.finish());
        QVERIFY(!dated.error().isEmpty());
        QCOMPARE(dated.state(), TrackRecorder::Paused);
        QCOMPARE(dated.waypoints().size(), 2);
        QVERIFY(dated.canSave());
    }
    QFile firstFile(QDir(datedPath).filePath(firstName));
    QVERIFY(firstFile.open(QIODevice::ReadOnly));
    QVERIFY(firstFile.readAll().contains("<link href=\"first%zz.jpg\""));
    firstFile.close();
    QVERIFY(QDir().rmdir(QDir(datedPath).filePath(secondName)));
    TrackRecorder dated(datedTracks, location, datedDb);
    QCOMPARE(dated.state(), TrackRecorder::Paused);
    QCOMPARE(dated.waypoints().size(), 2);
    QVERIFY(dated.canSave());
    QVERIFY2(dated.finish(), qPrintable(dated.error()));
    QCOMPARE(datedTracks.rowCount(), 2);
    QCOMPARE(QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files).size(), 2);
    QFile secondFile(QDir(datedPath).filePath(secondName));
    QVERIFY(secondFile.open(QIODevice::ReadOnly));
    QVERIFY(secondFile.readAll().contains("<link href=\"second&amp;.jpg\""));
    }
}

void MapViewTest::addsRecordingWaypointWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("draft.sqlite")));
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.1601, 56.9272), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    window->grabWindow();
    const QPoint center(window->width() / 2, window->height() / 2);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, center, window);
    openPlaceActions(window, touch);
    window->grabWindow();
    tap("saveWaypointAtPlace");
    QTRY_VERIFY(item("saveWaypointToCurrentRecording") && item("saveWaypointToCurrentRecording")->isVisible());
    QVERIFY(item("saveWaypointToCurrentRecording")->property("checked").toBool());
    tap("trackWaypointName");
    QTRY_VERIFY(item("trackWaypointName")->hasActiveFocus());
    for (const char key : QByteArray("water"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("trackWaypointName")->property("text").toString(), QStringLiteral("water"));
    QVERIFY(item("trackWaypointIcon"));
    revealControl(item("trackWaypointIcon"));
    tap("trackWaypointIcon");
    QTRY_VERIFY(item("trackWaypointIcon")->hasActiveFocus());
    for (const char key : QByteArray("special_star")) {
        if (key == '_')
            QTest::keyClick(window, Qt::Key_Underscore);
        else
            QTest::keyClick(window, key);
    }
    QTRY_COMPARE(item("trackWaypointIcon")->property("text").toString(), QStringLiteral("special_star"));
    saveScreenshot(window, QStringLiteral("phone-recording-waypoint.png"));
    tap("saveTrackWaypoint");
    QTRY_COMPARE(recorder.waypoints().size(), 1);
    QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("water"));
    QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("icon")).toString(),
             QStringLiteral("special_star"));
    QCOMPARE(tracks.rowCount(), 0);
}
