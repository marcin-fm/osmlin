#include <OsmAndCore/QtExtensions.h>

#include "OfflineMapsTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/MapSession.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "storage/StorageLocation.h"
#include "plugins/PluginPackages.h"

#include <QAccessible>
#include <QDir>
#include <QGuiApplication>
#include <QFile>
#include <QInputMethodEvent>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void OfflineMapsTest::rejectsStorageRestartWhileBusy()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("storage.ini")), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath(QStringLiteral("data")));
    QQmlApplicationEngine workflowEngine;
    QQmlComponent workflowComponent(&workflowEngine,
                                    QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/StorageLocationWorkflow.qml")));
    QVERIFY2(workflowComponent.isReady(), qPrintable(workflowComponent.errorString()));
    QVariantMap workflowProperties{
        {QStringLiteral("storage"), QVariant::fromValue(&storage)},
        {QStringLiteral("pageStack"), QVariant::fromValue<QObject *>(nullptr)},
        {QStringLiteral("backgroundBusy"), true}
    };
    auto *standaloneWorkflow = workflowComponent.createWithInitialProperties(workflowProperties);
    QVERIFY2(standaloneWorkflow, qPrintable(workflowComponent.errorString()));
    QSignalSpy workflowMessageSpy(standaloneWorkflow, SIGNAL(messageRequested(QString)));
    QSignalSpy workflowRestartSpy(standaloneWorkflow, SIGNAL(restartRequested()));
    QVERIFY(workflowMessageSpy.isValid());
    QVERIFY(workflowRestartSpy.isValid());
    QVERIFY(QMetaObject::invokeMethod(standaloneWorkflow, "requestRestart"));
    QVERIFY(!standaloneWorkflow->property("restartForStorage").toBool());
    QCOMPARE(workflowMessageSpy.size(), 1);
    QCOMPARE(workflowRestartSpy.size(), 0);

    standaloneWorkflow->setProperty("backgroundBusy", false);
    QVERIFY(QMetaObject::invokeMethod(standaloneWorkflow, "requestRestart"));
    QVERIFY(standaloneWorkflow->property("restartForStorage").toBool());
    QCOMPARE(workflowRestartSpy.size(), 1);
    delete standaloneWorkflow;
}

void OfflineMapsTest::storageWorkflowRestartAndCloseTransitions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("storage.ini")), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath(QStringLiteral("data")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720}
    });
    QVERIFY(window);
    auto *workflow = window->findChild<QObject *>(QStringLiteral("storageLocationWorkflow"));
    auto *background = window->findChild<QObject *>(QStringLiteral("backgroundOperations"));
    QVERIFY(workflow);
    QVERIFY(background);
    background->setProperty("quitAfterCancellation", true);
    const bool quitOnLastWindowClosed = QGuiApplication::quitOnLastWindowClosed();
    QGuiApplication::setQuitOnLastWindowClosed(false);
    const auto restoreQuitOnLastWindowClosed = qScopeGuard(
        [quitOnLastWindowClosed] {
            QGuiApplication::setQuitOnLastWindowClosed(quitOnLastWindowClosed);
        });
    QVERIFY(!window->close());
    QVERIFY(window->isVisible());

    window->setProperty("restartForStorage", true);
    const bool rootRestartForStorage = window->property("restartForStorage").toBool();
    const bool workflowRestartForStorage = workflow->property("restartForStorage").toBool();
    const bool closeAccepted = window->close();
    const bool windowHidden = !window->isVisible();
    QVERIFY(rootRestartForStorage);
    QVERIFY(workflowRestartForStorage);
    QVERIFY(closeAccepted);
    QVERIFY(windowHidden);
}

template<class Find, class Tap>
static void enterStoragePath(QQuickWindow *window, const Find &pathField, const Tap &tap, const QString &path)
{
    tap(pathField());
    QTRY_VERIFY(pathField()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QInputMethodEvent input;
    input.setCommitString(path);
    QCoreApplication::sendEvent(pathField(), &input);
    QCOMPARE(pathField()->property("text").toString(), path);
}

template<class Tap>
static void chooseStorageFolder(QQuickWindow *window, const QTemporaryDir &directory,
                                const QString &destination, StorageLocation &storage, const Tap &tap)
{
    const auto choose = [window] { return sceneItem(window->contentItem(), "chooseDataLocation"); };
    QTRY_VERIFY(choose() && choose()->isVisible());
    revealControl(choose());
    tap(choose());
    auto *chooser = window->findChild<QObject *>("storageFolderChooser");
    QTRY_VERIFY(chooser && chooser->property("visible").toBool());
    const auto pathField = [window] { return sceneItem(window->contentItem(), "storageFolderPath"); };
    QTRY_VERIFY(pathField() && pathField()->isVisible());
    tap(pathField());
    QTRY_VERIFY(pathField()->hasActiveFocus());
    enterStoragePath(window, pathField, tap, directory.filePath("missing"));
    if (QTest::currentTestFailed())
        return;
    const auto openPath = [window] { return sceneItem(window->contentItem(), "storageFolderOpenPath"); };
    QTRY_VERIFY(openPath() && openPath()->isEnabled());
    tap(openPath());
    const auto pathError = [window] { return sceneItem(window->contentItem(), "storageFolderPathError"); };
    QTRY_VERIFY(pathError() && pathError()->isVisible());
    auto *accessiblePathError = QAccessible::queryAccessibleInterface(pathError());
    QVERIFY(accessiblePathError);
    QCOMPARE(accessiblePathError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessiblePathError->text(QAccessible::Name),
             pathError()->property("text").toString());
    const auto selectFolder = [window] { return sceneItem(window->contentItem(), "storageFolderSelect"); };
    QTRY_VERIFY(selectFolder() && !selectFolder()->isEnabled());
    QVERIFY(!storage.pending());
    enterStoragePath(window, pathField, tap, destination);
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Return);
    auto *parentButton = sceneItem(window->contentItem(), "storageFolderUp");
    QVERIFY(parentButton);
    QVERIFY(QMetaObject::invokeMethod(parentButton, "clicked"));
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(directory.path()));
    QVariant childResult;
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateChild", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(destination)))));
    QVERIFY(childResult.toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateChild", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("stale-child"))))));
    QVERIFY(!childResult.toBool());
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(destination));
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateTo", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("missing"))))));
    QVERIFY(!childResult.toBool());
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(destination));
    QVERIFY(QMetaObject::invokeMethod(chooser, "initialize",
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("missing"))))));
    QVERIFY(chooser->property("selectedFolder").toUrl().isEmpty());
    QVERIFY(!selectFolder()->isEnabled());
    QVERIFY(pathError()->isVisible());
    enterStoragePath(window, pathField, tap, destination);
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!pathError()->isVisible());
    QTRY_VERIFY(selectFolder()->isVisible() && selectFolder()->isEnabled());
    auto *folderModel = window->findChild<QObject *>("storageFolderModel");
    QVERIFY(folderModel);
    QTRY_COMPARE(folderModel->property("folder").toUrl(), QUrl::fromLocalFile(destination));
    auto *currentFolder = sceneItem(window->contentItem(), "storageFolderCurrent");
    QTRY_VERIFY(currentFolder);
    QTRY_COMPARE(currentFolder->property("text").toString(), destination);
    auto *folderCapacity = sceneItem(window->contentItem(), "storageFolderCapacity");
    QTRY_VERIFY(folderCapacity && folderCapacity->isVisible());
    // Free space can change while the folder model loads. Refresh the same
    // selection before comparing its label to a new filesystem sample.
    const auto refreshCapacity = [&] {
        QVariant accepted;
        const auto url = QUrl::fromLocalFile(destination);
        return QMetaObject::invokeMethod(chooser, "navigateTo", Q_RETURN_ARG(QVariant, accepted),
                                         Q_ARG(QVariant, QVariant::fromValue(url)))
            && accepted.toBool() && chooser->property("selectedFolder").toUrl() == url
            && folderCapacity->property("text").toString() == storage.pathSpaceDescription(destination);
    };
    QCOMPARE(folderCapacity->property("text").toString(), chooser->property("folderCapacity").toString());
    if (folderCapacity->property("text").toString() != storage.pathSpaceDescription(destination))
        QTRY_VERIFY(refreshCapacity());
    saveScreenshot(window, QStringLiteral("storage-folder-chooser.png"));
    tap(selectFolder());
}

void OfflineMapsTest::storageSettingsRestartWithTouch()
{
    {
        QSettings firstRunSettings;
        firstRunSettings.remove(QStringLiteral("firstRun"));
        firstRunSettings.sync();
    }
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    const auto destination = directory.filePath(QStringLiteral("destination #1 % bad"));
    QVERIFY(QDir().mkpath(destination));
    QVERIFY(QDir().mkpath(directory.filePath("stale-child")));
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    MapDownloads downloads(directory.filePath("data/maps"), QUrl::fromLocalFile(directory.filePath("missing")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    revealControl(storageButton());
    tap(storageButton());
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    waitForLayers(window);
    auto *dataCapacity = sceneItem(window->contentItem(), "storageDataCapacity");
    QTRY_VERIFY(dataCapacity && dataCapacity->isVisible());
    // Re-evaluate the dataPath binding synchronously with each fresh sample.
    const auto currentCapacity = [&] {
        storage.changed();
        return dataCapacity->property("text").toString();
    };
    QTRY_COMPARE(currentCapacity(), storage.pathSpaceDescription(storage.dataPath()));
    QVERIFY(!storage.schedule(QUrl::fromLocalFile(directory.filePath("missing")), false));
    auto *storageError = sceneItem(window->contentItem(), "storageSettingsError");
    QTRY_VERIFY(storageError && storageError->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(storageError);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), storage.error());
    chooseStorageFolder(window, directory, destination, storage, tap);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(storage.pending());
    QVERIFY(storage.error().isEmpty());
    QVERIFY(!storageError->isVisible());
    QCOMPARE(settings.value(QStringLiteral("storage/pendingParent")).toString(), destination);
    const auto start = [window] { return sceneItem(window->contentItem(), "startStorageMigration"); };
    QTRY_VERIFY(start() && start()->isVisible());
    revealControl(start());
    saveScreenshot(window, QStringLiteral("storage-settings-pending.png"));
    tap(start());
    auto *dialog = window->findChild<QObject *>("storageRestartConfirmation");
    QTRY_VERIFY(dialog && dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(storage.pending());
    const auto cancel = [window] { return sceneItem(window->contentItem(), "cancelScheduledStorage"); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    revealControl(cancel());
    tap(cancel());
    QTRY_VERIFY(!storage.pending());
}

// Runs only in the restarted test process, against the migrated storage root.
static void verifyMigratedLibrariesInChild(const QString &reopenRoot)
{
    QSettings reopened(reopenRoot + "/storage.ini", QSettings::IniFormat);
    StorageLocation storage(reopened, reopenRoot + "/data");
    QVERIFY(storage.available());
    QVERIFY(storage.dataPath() != reopenRoot + "/data");
    QCOMPARE(reopened.value(QStringLiteral("map/files")).toStringList(),
             QStringList{storage.dataPath() + "/maps/fixture.obf"});
    MapDownloads maps(storage.dataPath() + "/maps");
    const auto installed = maps.installedMaps();
    QCOMPARE(installed.size(), 1);
    QQuickWindow window;
    window.resize(390, 720);
    MapView map(window.contentItem());
    map.setSize(window.size());
    MapSession session(map, reopened);
    session.restore(installed);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_COMPARE(map.openedMaps(), installed);
    Favorites favorites(storage.dataPath() + "/favorites/favorites.gpx");
    QCOMPARE(favorites.rowCount(), 1);
    const auto place = favorites.favoriteDetails(0);
    QCOMPARE(place.value("name").toString(), QStringLiteral("Saved place"));
    QCOMPARE(place.value("group").toString(), QStringLiteral("Trips"));
    QCOMPARE(place.value("location").toPointF(), QPointF(2, 48));
    Tracks tracks(storage.dataPath() + "/tracks");
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(tracks.isShown(0) || tracks.setShown(0, true));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().points, (QList<QPointF>{{2, 48}, {2.1, 48.1}}));
    PluginPackages plugins(storage.dataPath() + "/plugin-packages");
    QCOMPARE(plugins.packages().size(), 1);
    map.setMapStyleDirectory(storage.dataPath() + "/rendering");
    plugins.restoreEnabledStyles(map, reopened);
    QVERIFY2(plugins.error().isEmpty(), qPrintable(plugins.error()));
    QVERIFY(map.setMapAppearance(QStringLiteral("storage_style"), 100, 100));
    QFile completion(reopenRoot + "/storage-reopen-complete");
    QVERIFY2(completion.open(QIODevice::WriteOnly), qPrintable(completion.errorString()));
    QCOMPARE(completion.write("complete"), qint64(8));
}

void OfflineMapsTest::migratedStorageReopensLibraries()
{
    using namespace MapDownloadFixtures;
    const auto reopenRoot = qEnvironmentVariable("OSMLIN_STORAGE_REOPEN_FIXTURE");
    if (!reopenRoot.isEmpty()) {
        verifyMigratedLibrariesInChild(reopenRoot);
        return;
    }
    QTemporaryDir directory;
    const QDir root(directory.path());
    QVERIFY(root.mkpath("data/maps"));
    QVERIFY(root.mkpath("destination"));
    const QString data = root.filePath("data");
    const QString settingsPath = root.filePath("storage.ini");
    QVERIFY(QFile::copy(testMap().toLocalFile(), data + "/maps/fixture.obf"));
    const auto sourceGpx = root.filePath("source.gpx");
    QVERIFY(writeFile(sourceGpx, QByteArrayLiteral(
        "<?xml version=\"1.0\"?><gpx version=\"1.1\" creator=\"test\" "
        "xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test track</name>"
        "<trkseg><trkpt lat=\"48\" lon=\"2\"/><trkpt lat=\"48.1\" lon=\"2.1\"/>"
        "</trkseg></trk></gpx>")));
    const auto package = root.filePath("plugin.osf");
    QVERIFY(writeFile(package, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.storage","name":{"":"Storage plugin"}},{"type":"FILE","pluginId":"example.storage","subtype":"rendering_style","file":"rendering/storage_style.render.xml"}]})"},
        {"rendering/storage_style.render.xml", R"(<renderingStyle name="Storage style" depends="default"/>)"}
    })));
    {
        Favorites favorites(data + "/favorites/favorites.gpx");
        QVERIFY(favorites.add("Saved place", "Trips", {2, 48}));
        Tracks tracks(data + "/tracks");
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(sourceGpx)));
        PluginPackages plugins(data + "/plugin-packages");
        MapView map;
        map.setMapStyleDirectory(data + "/rendering");
        QSettings settings(settingsPath, QSettings::IniFormat);
        plugins.restoreEnabledStyles(map, settings);
        QVERIFY2(plugins.importPackage(QUrl::fromLocalFile(package)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.storage"), true), qPrintable(plugins.error()));
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("map/files"), QStringList{data + "/maps/fixture.obf"});
        settings.setValue(QStringLiteral("map/center"), QPointF(24.16, 56.93));
        settings.setValue(QStringLiteral("map/zoom"), 14);
        StorageLocation storage(settings, data);
        QVERIFY(storage.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
        QVERIFY2(storage.migrate(), qPrintable(storage.error()));
    }
    // A reference back to the original library must not satisfy the reopen checks.
    QVERIFY(QDir(root).rename("data", "unmounted"));
    QVERIFY(!root.exists("data"));
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("OSMLIN_STORAGE_REOPEN_FIXTURE"), root.path());
    child.setProcessEnvironment(environment);
    QVERIFY(restartCurrentCase(child, root.filePath("storage-reopen-complete")));
}
