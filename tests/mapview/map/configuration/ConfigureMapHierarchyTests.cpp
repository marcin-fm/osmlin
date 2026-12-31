#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/MapSession.h"
#include "settings/ApplicationProfiles.h"
#include <QQmlApplicationEngine>
#include <QDir>
#include <QImage>
#include <QQuickWindow>
#include <QSettings>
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
