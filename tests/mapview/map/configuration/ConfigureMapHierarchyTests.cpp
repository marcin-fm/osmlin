#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/TerrainGeoTiffFixture.h"
#include <QQmlExpression>
#include <QQmlComponent>
#include "map/MapView.h"
#include "map/MapSession.h"
#include "settings/ApplicationProfiles.h"
#include <QQmlApplicationEngine>
#include <QDir>
#include <QImage>
#include <QQuickWindow>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::terrainAppearanceProfileSwitch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->setTopographyEnabled(true);
    map->setTerrainMode(MapView::Hillshade);
    profiles.setActive(QStringLiteral("bicycle"));
    map->setTerrainOpacity(81);
    profiles.setActive(QStringLiteral("default"));
    map->setTerrainOpacity(63);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *list = item("mapConfigurationList");
    QVERIFY(list);
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size() && !entries.at(index).toMap().value(QStringLiteral("terrainOverlay")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
    QTRY_VERIFY(item("terrainOverlay"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("terrainOverlay")));
    auto *parent = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    QTRY_VERIFY(parent && parent->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("terrainAppearance")));
    auto *editor = window->findChild<QObject *>(QStringLiteral("terrainAppearanceDialog"));
    QTRY_VERIFY(editor && editor->property("opened").toBool());
    map->setTerrainOpacity(49);
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(map->terrainOpacity(), 81);
    if (editor->property("opened").toBool())
        QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!editor->property("visible").toBool());
    QCOMPARE(map->terrainOpacity(), 81);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->terrainOpacity(), 63);
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(map->terrainOpacity(), 81);
}

void MapViewTest::terrainNestedProfileDialog()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("preview.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    // Connect before constructing any QML receivers. The outer notification
    // must reach the page after the nested activation has reopened the editor.
    std::function<void()> nested;
    QQmlApplicationEngine engine;
    QQmlComponent relay(&engine);
    relay.setData(R"(
        import QtQml
        Connections {
            function onActiveChanged() { objectName = target.active }
        }
    )", QUrl());
    QScopedPointer<QObject> observer(relay.createWithInitialProperties(
        {{QStringLiteral("target"), QVariant::fromValue(&profiles)}}));
    QVERIFY2(observer, qPrintable(relay.errorString()));
    connect(observer.data(), &QObject::objectNameChanged, &engine, [&] {
        if (nested && profiles.active() == QStringLiteral("bicycle"))
            nested();
    });
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->setTopographyEnabled(true);
    map->setTerrainMode(MapView::Hillshade);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *page = item("configureMapPage");
    QVERIFY(page);
    QCOMPARE(page->property("profiles").value<ApplicationProfiles *>(), &profiles);
    auto *parent = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    auto *editor = window->findChild<QObject *>(QStringLiteral("terrainAppearanceDialog"));
    QVERIFY(parent && editor);
    const auto open = [&] {
        QVERIFY(QMetaObject::invokeMethod(parent, "open"));
        QTRY_VERIFY(parent->property("opened").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, item("terrainAppearance")));
        QTRY_VERIFY(editor->property("opened").toBool());
        QVERIFY(map->terrainPreviewForProfile(editor->property("token").toInt(), &profiles));
    };
    open();
    const auto old = editor->property("token").toInt();
    map->setTerrainOpacity(49);
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!editor->property("visible").toBool());
    QTRY_VERIFY(!parent->property("visible").toBool());
    QVERIFY(!map->finishTerrainPreview(old, true));
    QVERIFY(!map->finishTerrainPreview(old, false));
    profiles.setActive(QStringLiteral("default"));
    open();
    const auto stale = editor->property("token").toInt();
    QSignalSpy revisions(page, SIGNAL(expansionRevisionChanged()));
    QVERIFY(revisions.isValid());
    int innerRevision = -1;
    const auto revision = [&] { return page->property("expansionRevision").toInt(); };
    const int initial = revision();
    int observed = -1;
    nested = [&] {
        observed = revision();
        profiles.setActive(QStringLiteral("default"));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_VERIFY(!parent->property("visible").toBool());
        open();
        innerRevision = page->property("expansionRevision").toInt();
    };
    profiles.setActive(QStringLiteral("bicycle"));
    nested = {};
    QCOMPARE(observed, initial);
    QCOMPARE(innerRevision, initial + 1);
    QCOMPARE(revisions.count(), 2);
    QVERIFY(innerRevision >= 0);
    QCOMPARE(page->property("expansionRevision").toInt(), innerRevision + 1);
    QTest::qWait(500);
    QVERIFY(parent->property("opened").toBool());
    QVERIFY(editor->property("opened").toBool());
    QVERIFY(!map->finishTerrainPreview(stale, false));
    QVERIFY(!map->finishTerrainPreview(stale, true));
    auto *spin = item("terrainMinimumZoom");
    QVERIFY(spin);
    auto *up = spin->property("up").value<QObject *>();
    QVERIFY(up);
    auto *indicator = up->property("indicator").value<QQuickItem *>();
    QVERIFY(indicator && indicator->isEnabled() && indicator->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, indicator));
    QTRY_COMPARE(map->terrainMinimumZoom(), 5);
    const auto key = QStringLiteral("map/appearance/default/terrainZoom/1/minimum");
    QVERIFY(!settings.contains(key));
    QQmlExpression apply(QQmlEngine::contextForObject(editor), editor, QStringLiteral("standardButton(QQC.Dialog.Apply)"));
    auto *button = apply.evaluate().value<QQuickItem *>();
    QVERIFY2(button, qPrintable(apply.error().toString()));
    QSignalSpy applied(editor, SIGNAL(applied()));
    QSignalSpy closed(editor, SIGNAL(closed()));
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_COMPARE(applied.size(), 1);
    QTRY_COMPARE(closed.size(), 1);
    QCOMPARE(settings.value(key).toInt(), 5);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("terrainAppearance")));
    QTRY_VERIFY(editor->property("opened").toBool());
    QCOMPARE(item("terrainMinimumZoom")->property("value").toInt(), 5);
    map->setTerrainMinimumZoom(7);
    QVERIFY(QMetaObject::invokeMethod(parent, "close"));
    QTRY_VERIFY(!editor->property("visible").toBool());
    QCOMPARE(map->terrainMinimumZoom(), 5);
    QCOMPARE(settings.value(key).toInt(), 5);
}

void MapViewTest::terrainUnboundProfileDialog()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("unbound.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    // No MapSession: an active token alone cannot identify the incoming profile.
    map->setTopographyEnabled(true);
    map->setTerrainMode(MapView::Hillshade);
    map->setTerrainOpacity(63);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *parent = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    auto *editor = window->findChild<QObject *>(QStringLiteral("terrainAppearanceDialog"));
    QVERIFY(parent && editor);
    QVERIFY(QMetaObject::invokeMethod(parent, "open"));
    QTRY_VERIFY(parent->property("opened").toBool());
    auto *button = sceneItem(window->contentItem(), QStringLiteral("terrainAppearance"));
    QVERIFY(button && CheckedTouch::tapControl(window, QTest::createTouchDevice(), button));
    QTRY_VERIFY(editor->property("opened").toBool());
    const auto token = editor->property("token").toInt();
    QVERIFY(map->terrainPreviewActive(token));
    QVERIFY(!map->terrainPreviewForProfile(token, &profiles));
    map->setTerrainOpacity(49);
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!parent->property("visible").toBool());
    QTRY_VERIFY(!editor->property("visible").toBool());
    QVERIFY(!map->terrainPreviewActive(token));
    QCOMPARE(map->terrainOpacity(), 63);
}

void MapViewTest::terrainFileRequestLifetime()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("files.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->setTopographyEnabled(true);
    map->setTerrainMode(MapView::Hillshade);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *parent = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    QVERIFY(parent);
    GDALAllRegister();
    double transform[] = {-1024, 16, 0, 1024, 0, -16};
    const auto path = directory.filePath(QStringLiteral("sample.tif"));
    writeTerrainGeoTiff(path, 128, transform);
    const QList<QUrl> valid{QUrl::fromLocalFile(path)};
    const QList<QUrl> invalid{QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.tif")))};
    const auto active = [&] { return parent->property("terrainPickerDialog").value<QObject *>(); };
    // Select the Qt Quick backend synchronously at request creation, before
    // open(). This fixture tests the handler, not platform focus restoration.
    QQmlComponent selector(&engine);
    selector.setData(R"(
        import QtQml
        import QtQuick.Dialogs
        Connections {
            readonly property bool forced: target && target.terrainPickerDialog
                && (target.terrainPickerDialog.options & FileDialog.DontUseNativeDialog) !== 0
            function onTerrainPickerDialogChanged() {
                if (target.terrainPickerDialog)
                    target.terrainPickerDialog.options |= FileDialog.DontUseNativeDialog
            }
        }
    )", QUrl());
    QScopedPointer<QObject> backend(selector.createWithInitialProperties(
        {{QStringLiteral("target"), QVariant::fromValue(parent)}}));
    QVERIFY2(backend, qPrintable(selector.errorString()));
    auto *touch = QTest::createTouchDevice();
    int attempt = 0;
    const auto choose = [&] {
        QVERIFY(QMetaObject::invokeMethod(parent, "open"));
        QTRY_VERIFY(parent->property("opened").toBool());
        QPointer<QQuickItem> button = sceneItem(window->contentItem(), QStringLiteral("chooseTerrainFiles"));
        QVERIFY(button);
        const auto unobscured = [&]() {
            QPointF point;
            const auto modal = QGuiApplication::modalWindow();
            const bool same = button && sceneItem(window->contentItem(), QStringLiteral("chooseTerrainFiles")) == button;
            const bool clippedIn = CheckedTouch::centerVisibleThroughClips(button, point);
            const bool inside = window->contentItem()->contains(point);
            bool transient = false;
            for (auto *other : QGuiApplication::topLevelWindows())
                if (other != window && other->isVisible() && other->transientParent() == window)
                    transient = true;
            return same && clippedIn && inside && parent->property("opened").toBool()
                && (!modal || modal == window) && !transient;
        };
        // A Weston window can lose keyboard activation after closing the
        // picker. Assert exposure and actual pointer delivery independently.
        QTRY_VERIFY(window->isExposed());
        QTRY_VERIFY(unobscured());
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY(frame.count());
        // A second tap at the same point inside Qt's double-click interval
        // emits doubleClicked instead of the independent clicked under test.
        if (attempt++)
            QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 1);
        QVERIFY(unobscured());
        QSignalSpy presses(button, SIGNAL(pressed()));
        QSignalSpy releases(button, SIGNAL(released()));
        QSignalSpy doubles(button, SIGNAL(doubleClicked()));
        QSignalSpy cancels(button, SIGNAL(canceled()));
        QVERIFY(releases.isValid() && cancels.isValid() && doubles.isValid());
        QSignalSpy clicks(button, SIGNAL(clicked()));
        QSignalSpy requests(parent, SIGNAL(terrainPickerDialogChanged()));
        QVERIFY(presses.isValid() && clicks.isValid() && requests.isValid());
        // Inspect the actual touch recipient, including overlays which
        // participate in childAt() but do not consume pointer events.
        const auto center = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTRY_VERIFY(button && button->property("pressed").toBool());
        QCOMPARE(presses.count(), 1);
        QCOMPARE(clicks.count(), 0);
        QCOMPARE(requests.count(), 0);
        QVERIFY(unobscured());
        QCOMPARE(sceneCenter(button), center);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTRY_COMPARE(presses.count(), 1);
        QTRY_COMPARE(releases.count(), 1);
        QCOMPARE(cancels.count(), 0);
        QCOMPARE(doubles.count(), 0);
        QTRY_COMPARE(clicks.count(), 1);
        QTRY_COMPARE(requests.count(), 1);
        QTRY_VERIFY(active());
        QVERIFY(backend->property("forced").toBool());
        QVERIFY(active()->property("visible").toBool());
    };
    // Simulate delayed delivery to the same handler used by FileDialog.accepted.
    const auto deliver = [&](QObject *request, const QList<QUrl> &files) {
        return QMetaObject::invokeMethod(parent, "acceptFiles", Q_ARG(QVariant, QVariant::fromValue(request)),
                                         Q_ARG(QVariant, QVariant::fromValue(files)));
    };
    QSignalSpy changes(map, &MapView::terrainChanged);
    for (bool changeProfile : {false, true}) {
        choose();
        if (QTest::currentTestFailed())
            return;
        QPointer<QObject> old = active();
        QVERIFY(old);
        if (changeProfile)
            profiles.setActive(QStringLiteral("bicycle"));
        else
            QVERIFY(QMetaObject::invokeMethod(parent, "close"));
        QVERIFY(deliver(old, valid));
        QVERIFY(deliver(old, invalid));
        QTRY_VERIFY(!parent->property("visible").toBool());
        QVERIFY(!active());
        QVERIFY(map->terrainFiles().isEmpty());
        QVERIFY(!parent->property("invalidFiles").toBool());
        QTRY_VERIFY(!old);
    }
    profiles.setActive(QStringLiteral("default"));
    choose();
    if (QTest::currentTestFailed())
        return;
    QPointer<QObject> retired = active();
    QVERIFY(retired);
    QSignalSpy rejected(retired, SIGNAL(rejected()));
    QVERIFY(QMetaObject::invokeMethod(retired, "close"));
    QVERIFY(retired);
    QCOMPARE(rejected.size(), 1);
    QVERIFY(!active());
    auto *chooseButton = sceneItem(window->contentItem(), QStringLiteral("chooseTerrainFiles"));
    QVERIFY(chooseButton && QMetaObject::invokeMethod(chooseButton, "clicked"));
    auto *fresh = active();
    QVERIFY(fresh);
    QVERIFY(retired && retired != fresh);
    QVERIFY(deliver(retired, invalid));
    QVERIFY(deliver(retired, valid));
    QVERIFY(deliver(nullptr, invalid));
    QCOMPARE(active(), fresh);
    QVERIFY(!parent->property("invalidFiles").toBool());
    QVERIFY(map->terrainFiles().isEmpty());
    QVERIFY(settings.value(QStringLiteral("map/terrainFiles")).toStringList().isEmpty());
    // Simulate a platform hiding the request before delivering its result.
    // Block all picker signals (including visibleChanged, accepted and
    // rejected) during close only. This tests the handler, not platform
    // notification order. The ordinary close above remains unblocked.
    QVERIFY(fresh->property("visible").toBool());
    QSignalSpy hiddenReject(fresh, SIGNAL(rejected()));
    QSignalSpy hiddenAccept(fresh, SIGNAL(accepted()));
    QVERIFY(hiddenReject.isValid() && hiddenAccept.isValid());
    {
        QSignalBlocker block(fresh);
        QVERIFY(QMetaObject::invokeMethod(fresh, "close"));
    }
    QVERIFY(!fresh->property("visible").toBool());
    QCOMPARE(hiddenReject.count(), 0);
    QCOMPARE(hiddenAccept.count(), 0);
    QCOMPARE(active(), fresh);
    changes.clear();
    QVERIFY(deliver(fresh, valid));
    QCOMPARE(map->terrainFiles(), valid);
    QCOMPARE(changes.size(), 1);
    QVERIFY(!active());
    QVERIFY(deliver(fresh, invalid));
    QVERIFY(deliver(fresh, {}));
    QCOMPARE(map->terrainFiles(), valid);
    QVERIFY(!parent->property("invalidFiles").toBool());
    QCOMPARE(changes.size(), 1);
    QCOMPARE(settings.value(QStringLiteral("map/terrainFiles")).toStringList(), QStringList{path});
}

void MapViewTest::configureMapProfileTabsAndSections()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("configureMapCategory-show"));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QSignalSpy activeChanges(&profiles, &ApplicationProfiles::activeChanged);
    QTRY_VERIFY(item("configureMapProfile-default")->property("highlighted").toBool());
    QVERIFY(tap("configureMapProfile-default"));
    QCOMPARE(activeChanges.count(), 0);
    QVERIFY(item("configureMapProfile-default")->property("highlighted").toBool());
    const auto custom = profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral("Test bicycle"));
    QVERIFY(!custom.isEmpty());
    QCoreApplication::processEvents();
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 0);
    QVERIFY(tap("configureMapCategory-show"));
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("configureMapCategory-show"));
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 0);
    QVERIFY(tap("configureMapProfile-bicycle"));
    QTRY_COMPARE(profiles.active(), QStringLiteral("bicycle"));
    QCOMPARE(activeChanges.count(), 1);
    QVERIFY(item("configureMapProfile-bicycle")->property("highlighted").toBool());
    QVERIFY(!item("configureMapProfile-default")->property("highlighted").toBool());
    QTRY_VERIFY(item("coordinateGridVisibility") && item("coordinateGridVisibility")->isVisible());
    QVERIFY(tap("configureMapProfile-default"));
    QTRY_COMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 2);
    QVERIFY(item("configureMapProfile-default")->property("highlighted").toBool());
    QVERIFY(!item("configureMapProfile-bicycle")->property("highlighted").toBool());
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    QVERIFY(tap("configureMapCategory-show"));
    QTRY_VERIFY(item("coordinateGridVisibility") && item("coordinateGridVisibility")->isVisible());
    auto *list = item("mapConfigurationList");
    QVERIFY(list);
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size() && !entries.at(index).toMap().value(QStringLiteral("localRaster")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
    QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
    QVERIFY(tap("localRasterSource"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("rasterSourceDialog"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(tap("chooseRasterDatabase"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker"));
    const int oldGeneration = picker->property("generation").toInt();
    // A duplicate activation must not replace the live picker or open another.
    QVERIFY(QMetaObject::invokeMethod(item("chooseRasterFolder"), "clicked"));
    QCOMPARE(window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker")), picker);
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto source = map->mapSource();
    QSignalSpy sourceChanges(map, &MapView::mapSourceChanged);
    QSignalSpy rasterChanges(map, &MapView::localRasterSourcesChanged);
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker")));
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(tap("localRasterSource"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tap("chooseRasterDatabase"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker")));
    QVERIFY(window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker"))->property("generation").toInt() != oldGeneration);
    // Simulate the old native picker returning into the new session.
    QVERIFY(QMetaObject::invokeMethod(dialog, "useSourceForRequest",
                                     Q_ARG(QVariant, QVariant(QUrl())),
                                     Q_ARG(QVariant, QVariant(oldGeneration))));
    QCOMPARE(map->mapSource(), source);
    QCOMPARE(sourceChanges.count(), 0);
    QCOMPARE(rasterChanges.count(), 0);
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("rasterDatabasePicker")));
    QCOMPARE(map->mapSource(), source);
    QVERIFY(tap("localRasterSource"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tap("chooseRasterFolder"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    const int oldFolderGeneration = window->findChild<QObject *>(QStringLiteral("rasterFolderPicker"))->property("generation").toInt();
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(tap("localRasterSource"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tap("chooseRasterFolder"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    // Reopen for a different role and deliver both old generations late.
    map->setRasterLayersEnabled(true);
    map->setRasterOverlay(true);
    const auto rasterEntries = list->property("model").toList();
    int rasterIndex = 0;
    while (rasterIndex < rasterEntries.size()
           && !rasterEntries.at(rasterIndex).toMap().value(QStringLiteral("rasterLayers")).toBool())
        ++rasterIndex;
    QVERIFY(rasterIndex < rasterEntries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, rasterIndex), Q_ARG(int, 2)));
    QTRY_VERIFY(item("chooseOverlaySource") && item("chooseOverlaySource")->isVisible());
    QVERIFY(tap("chooseOverlaySource"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(dialog->property("role").toInt(), static_cast<int>(MapView::OverlayRaster));
    QVERIFY(tap("chooseRasterFolder"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "useSourceForRequest",
                                     Q_ARG(QVariant, QVariant(QUrl())),
                                     Q_ARG(QVariant, QVariant(oldGeneration))));
    QVERIFY(QMetaObject::invokeMethod(dialog, "useSourceForRequest",
                                     Q_ARG(QVariant, QVariant(QUrl())),
                                     Q_ARG(QVariant, QVariant(oldFolderGeneration))));
    QCOMPARE(map->mapSource(), source);
    QCOMPARE(rasterChanges.count(), 0);
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("rasterFolderPicker")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
    QVERIFY(tap("localRasterSource"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    const auto tileDir = directory.filePath(QStringLiteral("tiles/1/0"));
    QVERIFY(QDir().mkpath(tileDir));
    QImage tile(256, 256, QImage::Format_RGB32);
    tile.fill(Qt::red);
    QVERIFY(tile.save(QDir(tileDir).filePath(QStringLiteral("0.png.tile")), "PNG"));
    const auto path = QUrl::fromLocalFile(directory.filePath(QStringLiteral("tiles")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "useSource", Q_ARG(QVariant, QVariant(path))));
    QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
    QCOMPARE(map->localRasterSource(MapView::BaseRaster), path);
}
