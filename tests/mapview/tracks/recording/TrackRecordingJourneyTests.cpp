#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QSqlDatabase>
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

void MapViewTest::importedRecordingIntervalControlsSyntheticSampling()
{
    const auto coldRoot = qEnvironmentVariable("OSMLIN_SYNTHETIC_INTERVAL_COLD_ROOT");
    const auto writerRoot = qEnvironmentVariable("OSMLIN_SYNTHETIC_INTERVAL_WRITER_ROOT");
    const auto stageToken = qEnvironmentVariable("OSMLIN_SYNTHETIC_INTERVAL_STAGE");
    if (!coldRoot.isEmpty() || !writerRoot.isEmpty()) {
        QVERIFY2(stageToken == QStringLiteral("orchestrated") && (coldRoot.isEmpty() != writerRoot.isEmpty()),
                 "Synthetic stage variables require the parent orchestrator");
    } else {
        QVERIFY2(stageToken.isEmpty() && qEnvironmentVariableIsEmpty("OSMLIN_SYNTHETIC_INTERVAL_PERSIST_60"),
                 "Unexpected inherited synthetic stage variables");
    }
    if (!coldRoot.isEmpty()) {
        QSettings settings(coldRoot + QStringLiteral("/settings.ini"), QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        Tracks tracks(coldRoot + QStringLiteral("/tracks"));
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, coldRoot + QStringLiteral("/cold.sqlite"), &settings, &profiles);
        profiles.setActive(QStringLiteral("car_1"));
        QCOMPARE(recorder.interval(), 60);
        recorder.start();
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        source->report(QPointF(0, 0), 0);
        source->report(QPointF(0, 0), 60);
        QCOMPARE(recorder.pointCount(), 1);
        source->report(QPointF(0, 0), 61);
        QCOMPARE(recorder.pointCount(), 2);
        const auto positions = recorder.recordedPositions();
        QCOMPARE(source->epoch.msecsTo(positions[1].timestamp()), qint64(61000));
        recorder.discard();
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(recorder.interval(), 10);
        qInfo("SYNTHETIC_READER_COMPLETE");
        return;
    }
    if (writerRoot.isEmpty()) {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto run = [&](const QString &variable, const QString &path, const QByteArray &marker, bool persist60) {
            QProcess process;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_WRITER_ROOT"));
            environment.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_COLD_ROOT"));
            environment.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_PERSIST_60"));
            environment.insert(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_STAGE"), QStringLiteral("orchestrated"));
            environment.insert(variable, path);
            if (persist60)
                environment.insert(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_PERSIST_60"), QStringLiteral("1"));
            process.setProcessEnvironment(environment);
            process.start(QCoreApplication::applicationFilePath(),
                          {QStringLiteral("importedRecordingIntervalControlsSyntheticSampling")});
            if (!process.waitForFinished(60000)) {
                process.kill();
                process.waitForFinished();
                return false;
            }
            if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
                qWarning().noquote() << process.readAllStandardOutput() << process.readAllStandardError();
                return false;
            }
            const auto output = process.readAllStandardOutput();
            return output.contains(marker);
        };
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("live"))));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("cold"))));
        QProcess negative;
        auto inherited = QProcessEnvironment::systemEnvironment();
        inherited.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_STAGE"));
        inherited.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_COLD_ROOT"));
        inherited.remove(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_PERSIST_60"));
        inherited.insert(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_WRITER_ROOT"), root.filePath(QStringLiteral("live")));
        negative.setProcessEnvironment(inherited);
        negative.start(QCoreApplication::applicationFilePath(),
                       {QStringLiteral("importedRecordingIntervalControlsSyntheticSampling")});
        QVERIFY(negative.waitForFinished(30000));
        QVERIFY(negative.exitStatus() == QProcess::NormalExit && negative.exitCode() != 0);
        QVERIFY(negative.readAllStandardOutput().contains("Synthetic stage variables require the parent orchestrator"));
        QVERIFY(run(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_WRITER_ROOT"), root.filePath(QStringLiteral("live")), "SYNTHETIC_WRITER_COMPLETE", false));
        QVERIFY(run(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_WRITER_ROOT"), root.filePath(QStringLiteral("cold")), "SYNTHETIC_WRITER_COMPLETE", true));
        QVERIFY(run(QStringLiteral("OSMLIN_SYNTHETIC_INTERVAL_COLD_ROOT"), root.filePath(QStringLiteral("cold")), "SYNTHETIC_READER_COMPLETE", false));
        qInfo("SYNTHETIC_ORCHESTRATION_COMPLETE");
        return;
    }
    QDir directory(writerRoot);
    const auto archive = directory.filePath(QStringLiteral("synthetic.osf"));
    const QByteArray items = R"({"version":3,"items":[{"type":"PROFILE","appMode":{"stringKey":"car","routingProfile":"CAR"},"file":"/profile_car.json"}]})";
    const QByteArray prefs = R"({"save_track_interval":"12000","save_global_track_interval":"30000"})";
    QVERIFY(MapDownloadFixtures::writeFile(archive, MapDownloadFixtures::archiveBytes({
        {"synthetic.osf/items.json", items}, {"synthetic.osf/profile_car.json", prefs}
    })));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(archive)).isEmpty());
    settings.setValue(QStringLiteral("recording/options/default"), QVariantMap{{"interval", 10}});
    profiles.setActive(QStringLiteral("car_1"));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("draft.sqlite")), &settings, &profiles);
    QCOMPARE(recorder.interval(), 30);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("recordingOptions")));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY2(item && item->isVisible() && item->isEnabled(), qPrintable(name));
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("recordingOptions"));
    auto *choice = sceneItem(window->contentItem(), QStringLiteral("recordingInterval"));
    QTRY_VERIFY(choice && choice->isVisible());
    QCOMPARE(choice->property("currentValue").toInt(), 30);
    // The location source is synthetic and was injected before constructing the recorder.
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    const QPointF point(0.0, 0.0);
    source->report(point, 0);
    source->report(point, 29);
    source->report(point, 30);
    QCOMPARE(recorder.pointCount(), 1);
    source->report(point, 31);
    QCOMPARE(recorder.pointCount(), 2);
    tap(QStringLiteral("recordingInterval"));
    QTRY_VERIFY(choice->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(choice->property("currentValue").toInt(), 60);
    tap(QStringLiteral("applyRecordingOptions"));
    QTRY_COMPARE(recorder.interval(), 60);
    source->report(point, 90);
    source->report(point, 91);
    QCOMPARE(recorder.pointCount(), 2);
    source->report(point, 92);
    QCOMPARE(recorder.pointCount(), 3);
    if (qEnvironmentVariableIntValue("OSMLIN_SYNTHETIC_INTERVAL_PERSIST_60") == 1) {
        recorder.discard();
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        qInfo("SYNTHETIC_WRITER_COMPLETE");
        return;
    }
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("recordingOptions")));
    tap(QStringLiteral("recordingOptions"));
    choice = sceneItem(window->contentItem(), QStringLiteral("recordingInterval"));
    QTRY_VERIFY(choice && choice->isVisible());
    QCOMPARE(choice->property("currentValue").toInt(), 60);
    tap(QStringLiteral("recordingInterval"));
    QTRY_VERIFY(choice->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(choice->property("currentValue").toInt(), 30);
    tap(QStringLiteral("applyRecordingOptions"));
    QTRY_COMPARE(recorder.interval(), 30);
    source->report(point, 121);
    source->report(point, 122);
    QCOMPARE(recorder.pointCount(), 3);
    source->report(point, 123);
    QCOMPARE(recorder.pointCount(), 4);
    const auto positions = recorder.recordedPositions();
    QCOMPARE(positions.size(), 4);
    QCOMPARE(source->epoch.msecsTo(positions[0].timestamp()), qint64(0));
    QCOMPARE(source->epoch.msecsTo(positions[1].timestamp()), qint64(31000));
    QCOMPARE(source->epoch.msecsTo(positions[2].timestamp()), qint64(92000));
    QCOMPARE(source->epoch.msecsTo(positions[3].timestamp()), qint64(123000));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(recorder.interval(), 10);
    profiles.setActive(QStringLiteral("car_1"));
    QCOMPARE(recorder.interval(), 30);
    recorder.discard();
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopenedSettings);
    reopenedProfiles.setActive(QStringLiteral("car_1"));
    TrackRecorder reopened(tracks, location, directory.filePath(QStringLiteral("reopened.sqlite")),
                           &reopenedSettings, &reopenedProfiles);
    QCOMPARE(reopened.interval(), 30);
    reopenedProfiles.setActive(QStringLiteral("default"));
    QCOMPARE(reopened.interval(), 10);
    qInfo("SYNTHETIC_WRITER_COMPLETE");
}

void MapViewTest::revealsRecordingKeyboardFocus()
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
    engine.setInitialProperties({{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QQuickItem *options = nullptr;
    QTRY_VERIFY((options = sceneItem(window->contentItem(), QStringLiteral("recordingOptions")))
                && options->isVisible());
    QVERIFY(QMetaObject::invokeMethod(options, "clicked"));
    QQuickItem *speed = nullptr;
    QTRY_VERIFY((speed = sceneItem(window->contentItem(), QStringLiteral("recordingMinimumSpeed")))
                && speed->isVisible());
    auto *label = sceneItem(window->contentItem(), QStringLiteral("recordingSpeedLabel"));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("recordingSettingsScroll"));
    QVERIFY(label && scroll);
    window->resize(580, 272);
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyRecordingOptions"));
    QVERIFY(apply);
    apply->forceActiveFocus(Qt::TabFocusReason);
    const auto visible = [scroll](QQuickItem *item) {
        return scroll->mapRectToScene(scroll->boundingRect()).adjusted(-1, -1, 1, 1)
            .contains(item->mapRectToScene(item->boundingRect()));
    };
    auto traverse = [&](Qt::Key key, Qt::KeyboardModifiers modifiers) {
        for (int i = 0; i < 12 && !speed->hasActiveFocus(); ++i) {
            QTest::keyClick(window, key, modifiers);
            QTest::qWait(120);
        }
        return speed->hasActiveFocus();
    };
    QVERIFY(traverse(Qt::Key_Tab, Qt::NoModifier));
    QTest::qWait(300);
    QVERIFY2(visible(speed) && visible(label), "Forward-focused speed and label are clipped");
    QTest::keyClick(window, Qt::Key_Tab);
    QTest::qWait(120);
    QVERIFY(traverse(Qt::Key_Backtab, Qt::ShiftModifier));
    QTest::qWait(300);
    QVERIFY2(visible(speed) && visible(label), "Reverse-focused speed and label are clipped");
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    QCOMPARE(recorder.minimumSpeed(), 0);
}

void MapViewTest::opensRecordingFromDrawerWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_time"), true));
    BundledPlugins plugins(settings);
    QVERIFY(plugins.activeIds().contains(QStringLiteral("osmand.monitoring")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(map->error().isEmpty());
    const auto recordingWidget = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("mapWidget-trip_recording_time"));
    };
    QTRY_VERIFY(recordingWidget() && recordingWidget()->isVisible());
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *touch = QTest::createTouchDevice();
    tapDrawerAction(window, drawer, action, touch,
                    QStringLiteral("phone-drawer-record-icon.png"));
    if (QTest::currentTestFailed()) return;
    auto *dialog = window->findChild<QObject *>(QStringLiteral("recordingDialog"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(dialog->property("canStart").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.monitoring"), false));
    QVERIFY(!plugins.activeIds().contains(QStringLiteral("osmand.monitoring")));
    QTRY_VERIFY(action->property("visible").toBool());
    QTRY_VERIFY(!recordingWidget() || !recordingWidget()->isVisible());
    QVERIFY(window->property("recordingAvailable").toBool());
    tapDrawerAction(window, drawer, action, touch,
                    QStringLiteral("phone-drawer-unfinished-recording.png"));
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(!dialog->property("canStart").toBool());
    recorder.pause();
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("toggleRecording"))
                || !sceneItem(window->contentItem(), QStringLiteral("toggleRecording"))->isVisible());
    QVERIFY(action->property("visible").toBool());
    recorder.discard();
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    QTRY_VERIFY(!action->property("visible").toBool());
    QVERIFY(!window->property("recordingAvailable").toBool());
}

static void prepareRecordingWidgets(ApplicationProfiles &profiles, QSettings &settings)
{
    const QStringList recordingIds{QStringLiteral("trip_recording_time"), QStringLiteral("monitoring"),
        QStringLiteral("trip_recording_max_speed"), QStringLiteral("trip_recording_avg_speed"),
        QStringLiteral("trip_recording_moving_time"), QStringLiteral("trip_recording_uphill"),
        QStringLiteral("trip_recording_downhill"), QStringLiteral("trip_recording_slope")};
    for (const auto &id : recordingIds)
        QVERIFY2(profiles.setWidgetVisible(id, true), qPrintable(id));
    QVERIFY(profiles.moveWidget(QStringLiteral("trip_recording_time"), -1));
    const auto legacyLayout = profiles.widgetsForLayout(QStringLiteral("landscape"));
    const auto originalLayout = profiles.widgets();
    QCOMPARE(legacyLayout.size(), originalLayout.size());
    QStringList movableIds;
    QStringList legacyRecordingIds;
    for (qsizetype i = 0; i < originalLayout.size(); ++i) {
        const auto original = originalLayout.at(i).toMap();
        const auto layoutEntry = legacyLayout.at(i).toMap();
        if (layoutEntry.contains(QStringLiteral("placement")))
            movableIds.append(layoutEntry.value(QStringLiteral("id")).toString());
        if (original.value(QStringLiteral("panel")) != QLatin1String("recording"))
            continue;
        QCOMPARE(layoutEntry.value(QStringLiteral("id")).toString(), original.value(QStringLiteral("id")).toString());
        legacyRecordingIds.append(layoutEntry.value(QStringLiteral("id")).toString());
    }
    QCOMPARE(movableIds.value(0), QStringLiteral("fps"));
    QCOMPARE(legacyRecordingIds, recordingIds);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
}

template<typename Tap>
static void chooseHikingActivity(QQuickWindow *window, const Tap &tap)
{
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
}

void MapViewTest::recordsTrackWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("widgets/default/panelOrder/landscape"),
                      QStringList{QStringLiteral("fps"), QStringLiteral("battery"), QStringLiteral("plain_time")});
    ApplicationProfiles profiles(settings);
    prepareRecordingWidgets(profiles, settings);
    if (QTest::currentTestFailed())
        return;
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
    chooseHikingActivity(window, tap);
    if (QTest::currentTestFailed())
        return;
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
    auto *pointCount = sceneItem(window->contentItem(), QStringLiteral("recordingPointCount"));
    QVERIFY(pointCount && pointCount->isVisible());
    QTRY_COMPARE(pointCount->property("text").toString(), QStringLiteral("0 points recorded"));
    source->report(first, 2);
    QTRY_COMPARE(pointCount->property("text").toString(), QStringLiteral("1 point recorded"));
    source->report(second, 3);
    QTRY_COMPARE(recorder.pointCount(), 2);
    QTRY_COMPARE(pointCount->property("text").toString(), QStringLiteral("2 points recorded"));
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
    QTRY_COMPARE(pointCount->property("text").toString(), QStringLiteral("Next fix starts a new segment"));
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

static void openRecordingMap(QQmlApplicationEngine &engine, Tracks &tracks, TrackRecorder &recorder,
                             QQuickWindow *&window)
{
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.1601, 56.9272), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
}

template<typename Find, typename Tap>
static void enterWaypointDetails(QQuickWindow *window, const Find &item, const Tap &tap)
{
    tap("trackWaypointName");
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("trackWaypointName")->hasActiveFocus());
    for (const char key : QByteArray("water"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("trackWaypointName")->property("text").toString(), QStringLiteral("water"));
    QVERIFY(item("trackWaypointIcon"));
    revealControl(item("trackWaypointIcon"));
    tap("trackWaypointIcon");
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("trackWaypointIcon")->hasActiveFocus());
    for (const char key : QByteArray("special_star")) {
        if (key == '_')
            QTest::keyClick(window, Qt::Key_Underscore);
        else
            QTest::keyClick(window, key);
    }
    QTRY_COMPARE(item("trackWaypointIcon")->property("text").toString(), QStringLiteral("special_star"));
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
    QQuickWindow *window = nullptr;
    openRecordingMap(engine, tracks, recorder, window);
    if (QTest::currentTestFailed())
        return;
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
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("saveWaypointToCurrentRecording") && item("saveWaypointToCurrentRecording")->isVisible());
    QVERIFY(item("saveWaypointToCurrentRecording")->property("checked").toBool());
    enterWaypointDetails(window, item, tap);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-recording-waypoint.png"));
    tap("saveTrackWaypoint");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(recorder.waypoints().size(), 1);
    QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("water"));
    QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("icon")).toString(),
             QStringLiteral("special_star"));
    QCOMPARE(tracks.rowCount(), 0);
}
