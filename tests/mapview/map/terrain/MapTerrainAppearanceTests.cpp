#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "../MapComboTouch.h"
#include "../MapChromeTest.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/MapStyles.h"
#include "map/appearance/MapAppearance.h"
#include "settings/ApplicationProfiles.h"
#include "search/ProjectedCoordinates.h"
#include "map/MapSession.h"
#include "plugins/BundledPlugins.h"
#include "desktop/PhonePalette.h"

#include <QStandardPaths>
#include <QGuiApplication>
#include <QImage>
#include <QMetaEnum>
#include <QMetaProperty>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/MapRendererTypes.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>

using namespace MapViewTestSupport;

void MapViewTest::rendersOfflineContourLines()
{
    const auto base = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    const auto contours = qEnvironmentVariable("OSMLIN_TEST_CONTOURS");
    if (base.isEmpty() || contours.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO and OSMLIN_TEST_CONTOURS to the regional standard and contour OBF files.");

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setContourZoom(0);
    const QList<QUrl> maps{QUrl::fromLocalFile(base), QUrl::fromLocalFile(contours)};
    map->restoreMaps(maps, {7.419, 43.738}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    const auto withoutContours = mapImage(window);
    saveScreenshot(window, QStringLiteral("phone-contours-off.png"));

    map->setContourZoom(11);
    QTRY_VERIFY(hasMapDetail(changedMapImage(window, {withoutContours})));
    QTest::qWait(400);
    QVERIFY(hasMapDetail(changedMapImage(window, {withoutContours})));
    saveScreenshot(window, QStringLiteral("phone-contours-on.png"));

    map->setContourZoom(0);
    QTRY_COMPARE(mapImage(window), withoutContours);
}

void MapViewTest::terrainPreviewOwnership()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("preview.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapView map;
    map.setTerrainMode(MapView::Hillshade);
    const int standalone = map.beginTerrainPreview();
    QVERIFY(standalone);
    map.setTerrainOpacity(25);
    QVERIFY(map.finishTerrainPreview(standalone, false));
    QCOMPARE(map.terrainOpacity(), 100);
    const QString a = QStringLiteral("default"), b = QStringLiteral("bicycle");
    const QString prefix = QStringLiteral("map/appearance/default/");
    const QString opacity = prefix + QStringLiteral("terrainOpacity/1");
    const QString palette = prefix + QStringLiteral("terrainPalette/1");
    const QString zoom = prefix + QStringLiteral("terrainZoom/1/");
    settings.setValue(QStringLiteral("map/terrainMode"), int(MapView::Hillshade));
    settings.setValue(palette, QStringLiteral("unavailable"));
    int stale = 0, fresh = 0;
    bool nested = false;
    connect(&profiles, &ApplicationProfiles::activeChanged, &map, [&] {
        if (!nested)
            return;
        if (profiles.active() == b) {
            profiles.setActive(a);
            fresh = map.beginTerrainPreview();
            QVERIFY(fresh);
        } else {
            QCOMPARE(profiles.activeGeneration(), quint64(2));
            QVERIFY(!map.terrainPreviewActive(stale));
            QVERIFY(!map.finishTerrainPreview(stale, true));
            QVERIFY(!map.finishTerrainPreview(stale, false));
            QCOMPARE(map.beginTerrainPreview(), 0);
        }
    });
    bool switchDuringSetter = false;
    const auto switchToB = [&] {
        if (std::exchange(switchDuringSetter, false))
            profiles.setActive(b);
    };
    connect(&map, &MapView::terrainChanged, &map, switchToB);
    connect(&map, &MapView::terrainPaletteChanged, &map, switchToB);
    connect(&map, &MapView::terrainZoomRangeChanged, &map, switchToB);
    {
        MapSession session(map, settings, &profiles);
        QCOMPARE(profiles.activeGeneration(), quint64(0));
        stale = map.beginTerrainPreview();
        QVERIFY(stale);
        QCOMPARE(map.beginTerrainPreview(), 0);
        profiles.setActive(a);
        profiles.setActive(QStringLiteral("unknown"));
        map.setTerrainMode(MapView::Hillshade);
        map.setTerrainMode(static_cast<MapView::TerrainMode>(-1));
        QCOMPARE(profiles.activeGeneration(), quint64(0));
        QVERIFY(map.terrainPreviewActive(stale));
        map.setTerrainOpacity(25);
        map.setTerrainZoomRange(6, 18);
        map.setTerrainPalette({});
        QVERIFY(!settings.contains(opacity));
        QVERIFY(!settings.contains(zoom + QStringLiteral("minimum")));
        QCOMPARE(settings.value(palette).toString(), QStringLiteral("unavailable"));
        nested = true;
        profiles.setActive(b);
        nested = false;
        QVERIFY(map.terrainPreviewActive(fresh));
        QCOMPARE(map.terrainOpacity(), 100);
        QCOMPARE(map.terrainMinimumZoom(), 4);
        QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("unavailable"));
        QVERIFY(map.finishTerrainPreview(fresh, true));
        QVERIFY(!settings.contains(opacity));
        settings.remove(QStringLiteral("map/terrainMode"));
        for (int field = 0; field < 3; ++field) {
            const auto token = map.beginTerrainPreview();
            QVERIFY(token);
            switchDuringSetter = true;
            if (field == 0)
                map.setTerrainOpacity(11);
            else if (field == 1)
                map.setTerrainZoomRange(6, 19);
            else
                map.setTerrainPalette({});
            QCOMPARE(profiles.active(), b);
            QVERIFY(!map.finishTerrainPreview(token, true));
            QCOMPARE(map.terrainOpacity(), 100);
            QCOMPARE(map.terrainMinimumZoom(), 4);
            QVERIFY(map.requestedTerrainPalette().isEmpty());
            profiles.setActive(a);
        }
        QVERIFY(!settings.contains(QStringLiteral("map/terrainFiles")));
        QVERIFY(!settings.contains(QStringLiteral("map/terrainMode")));
        for (const auto &key : settings.allKeys())
            QVERIFY(!key.startsWith(QStringLiteral("map/appearance/bicycle/terrain")));
        const auto cancel = map.beginTerrainPreview();
        map.setTerrainPalette({});
        map.setTerrainOpacity(55);
        switchDuringSetter = true;
        QVERIFY(!map.finishTerrainPreview(cancel, false));
        QCOMPARE(profiles.active(), b);
        QCOMPARE(map.terrainOpacity(), 100);
        profiles.setActive(a);
        const auto apply = map.beginTerrainPreview();
        map.setTerrainOpacity(61);
        map.setTerrainMinimumZoom(6);
        QVERIFY(map.finishTerrainPreview(apply, true));
        QVERIFY(!map.finishTerrainPreview(apply, true));
        QCOMPARE(settings.value(opacity).toInt(), 61);
        QCOMPARE(settings.value(zoom + QStringLiteral("minimum")).toInt(), 6);
        QVERIFY(!settings.contains(zoom + QStringLiteral("maximum")));
        for (const auto &invalid : {QStringLiteral("6"), QStringLiteral("malformed")}) {
            profiles.setActive(b);
            settings.setValue(zoom + QStringLiteral("minimum"), 18);
            settings.setValue(zoom + QStringLiteral("maximum"), invalid);
            profiles.setActive(a);
            QCOMPARE(map.terrainMinimumZoom(), 4);
            QCOMPARE(map.terrainMaximumZoom(), 17);
            const auto repair = map.beginTerrainPreview();
            map.setTerrainMinimumZoom(5);
            QVERIFY(map.finishTerrainPreview(repair, true));
            profiles.setActive(b);
            profiles.setActive(a);
            QCOMPARE(map.terrainMinimumZoom(), 5);
            QCOMPARE(map.terrainMaximumZoom(), 17);
        }
        const auto mode = map.beginTerrainPreview();
        map.setTerrainOpacity(13);
        map.setTerrainMode(MapView::Slope);
        QVERIFY(!map.finishTerrainPreview(mode, false));
        QCOMPARE(settings.value(QStringLiteral("map/terrainMode")).toInt(), int(MapView::Slope));
        QVERIFY(!settings.contains(prefix + QStringLiteral("terrainOpacity/2")));
        QVERIFY(!settings.contains(prefix + QStringLiteral("terrainPalette/2")));
        map.setTerrainMode(MapView::Hillshade);
        QCOMPARE(map.terrainOpacity(), 61);
        profiles.setActive(b);
        const auto disabled = map.beginTerrainPreview();
        const auto generation = profiles.activeGeneration();
        QVERIFY(profiles.setAvailable(b, false));
        QCOMPARE(profiles.activeGeneration(), generation + 1);
        QVERIFY(!map.finishTerrainPreview(disabled, true));
        profiles.setActive(b);
        QCOMPARE(profiles.activeGeneration(), generation + 1);
        const auto custom = profiles.createProfile(a, QStringLiteral("Preview test"));
        QVERIFY(!custom.isEmpty());
        profiles.setActive(custom);
        QCOMPARE(profiles.active(), custom);
        const auto removed = map.beginTerrainPreview();
        map.setTerrainOpacity(36);
        const auto beforeRemoval = profiles.activeGeneration();
        QVERIFY(profiles.removeProfile(custom));
        QCOMPARE(profiles.activeGeneration(), beforeRemoval + 1);
        QVERIFY(!map.finishTerrainPreview(removed, true));
        for (const auto &key : settings.allKeys())
            QVERIFY(!key.startsWith(QStringLiteral("map/appearance/") + custom + u'/'));
        stale = map.beginTerrainPreview();
        QVERIFY(stale);
        map.setTerrainOpacity(12);
    }
    QVERIFY(!map.finishTerrainPreview(stale, true));
    QCOMPARE(settings.value(opacity).toInt(), 61);
}

void MapViewTest::terrainPreviewZoomPersistence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto prefix = QStringLiteral("map/appearance/default/terrainZoom/1/");
    const auto lo = prefix + QStringLiteral("minimum");
    const auto hi = prefix + QStringLiteral("maximum");
    int number = 0;
    for (bool editMinimum : {true, false}) {
        for (bool direct : {true, false}) {
            for (const auto &seed : {QStringLiteral("reversed"), QStringLiteral("malformed"), QStringLiteral("absent")}) {
                const auto path = directory.filePath(QString::number(++number) + QStringLiteral(".ini"));
                const int minimum = editMinimum ? 5 : 4;
                const int maximum = editMinimum ? 17 : 16;
                {
                    QSettings settings(path, QSettings::IniFormat);
                    settings.setValue(QStringLiteral("map/terrainMode"), int(MapView::Hillshade));
                    if (seed == QStringLiteral("reversed")) {
                        settings.setValue(lo, 18);
                        settings.setValue(hi, 6);
                    } else if (seed == QStringLiteral("malformed")) {
                        settings.setValue(editMinimum ? hi : lo, QStringLiteral("bad"));
                    }
                    ApplicationProfiles profiles(settings);
                    MapView map;
                    MapSession session(map, settings, &profiles);
                    QCOMPARE(map.terrainMinimumZoom(), 4);
                    QCOMPARE(map.terrainMaximumZoom(), 17);
                    const auto oldLo = settings.value(lo);
                    const auto oldHi = settings.value(hi);
                    const bool hadLo = settings.contains(lo);
                    const bool hadHi = settings.contains(hi);
                    const auto unchanged = [&] {
                        QCOMPARE(settings.contains(lo), hadLo);
                        QCOMPARE(settings.contains(hi), hadHi);
                        QCOMPARE(settings.value(lo), oldLo);
                        QCOMPARE(settings.value(hi), oldHi);
                    };
                    QVERIFY(map.finishTerrainPreview(map.beginTerrainPreview(), true));
                    unchanged();
                    const int cancel = map.beginTerrainPreview();
                    map.setTerrainZoomRange(7, 15);
                    QVERIFY(map.finishTerrainPreview(cancel, false));
                    unchanged();
                    const int opacity = map.beginTerrainPreview();
                    map.setTerrainOpacity(43);
                    QVERIFY(map.finishTerrainPreview(opacity, true));
                    unchanged();
                    const int token = direct ? 0 : map.beginTerrainPreview();
                    if (editMinimum)
                        map.setTerrainMinimumZoom(minimum);
                    else
                        map.setTerrainMaximumZoom(maximum);
                    if (!direct)
                        QVERIFY(map.finishTerrainPreview(token, true));
                    if (seed == QStringLiteral("absent"))
                        QVERIFY(!settings.contains(editMinimum ? hi : lo));
                    profiles.setActive(QStringLiteral("bicycle"));
                    profiles.setActive(QStringLiteral("default"));
                    QCOMPARE(map.terrainMinimumZoom(), minimum);
                    QCOMPARE(map.terrainMaximumZoom(), maximum);
                    settings.sync();
                    QCOMPARE(settings.status(), QSettings::NoError);
                }
                QSettings reopened(path, QSettings::IniFormat);
                ApplicationProfiles profiles(reopened);
                MapView map;
                MapSession session(map, reopened, &profiles);
                QCOMPARE(map.terrainMinimumZoom(), minimum);
                QCOMPARE(map.terrainMaximumZoom(), maximum);
            }
        }
    }
}

void MapViewTest::terrainModeReentrantRestoration()
{
    MapView map;
    const auto *meta = map.metaObject();
    const auto *owner = &MapTerrainView::staticMetaObject;
    for (const char *name : {"contourZoom", "terrainMode", "terrainPalettes", "terrainPalette",
                             "requestedTerrainPalette", "terrainFiles", "terrainOpacity",
                             "terrainMinimumZoom", "terrainMaximumZoom", "topographyEnabled"}) {
        const int index = meta->indexOfProperty(name);
        QVERIFY(index >= 0);
        QCOMPARE(meta->property(index).enclosingMetaObject(), owner);
        QVERIFY(meta->property(index).hasNotifySignal());
    }
    for (const char *signature : {"contourZoomChanged()", "terrainChanged()", "terrainModeChanged()",
                                  "terrainPaletteChanged()", "terrainPalettesChanged()",
                                  "terrainZoomRangeChanged()", "topographyEnabledChanged()",
                                  "refreshTerrainPalettes()", "terrainPaletteText(bool)",
                                  "saveTerrainPaletteText(QString,bool)", "setTerrainZoomRange(int,int)",
                                  "setTerrainFiles(QList<QUrl>)"}) {
        const int index = meta->indexOfMethod(signature);
        QVERIFY2(index >= 0, signature);
        QCOMPARE(meta->method(index).enclosingMetaObject(), owner);
    }
    const int enumIndex = meta->indexOfEnumerator("TerrainMode");
    QVERIFY(enumIndex >= 0);
    const auto modes = meta->enumerator(enumIndex);
    QCOMPARE(modes.enclosingMetaObject(), owner);
    QCOMPARE(modes.keyToValue("NoTerrain"), 0);
    QCOMPARE(modes.keyToValue("Hillshade"), 1);
    QCOMPARE(modes.keyToValue("Slope"), 2);
    QCOMPARE(modes.keyToValue("Altitude"), 3);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQml\nimport Osmlin 1.0\n"
                      "QtObject { property int slope: MapView.Slope }", QUrl());
    QScopedPointer<QObject> qmlObject(component.create());
    QVERIFY2(qmlObject, qPrintable(component.errorString()));
    QCOMPARE(qmlObject->property("slope").toInt(), 2);
    map.setTerrainPalette(QStringLiteral("missing"));
    QStringList events;
    connect(&map, &MapView::terrainModeChanged, &map, [&] {
        events.append(QStringLiteral("mode"));
        map.setTerrainOpacity(42);
        map.setTerrainZoomRange(5, 18);
        map.setTerrainPalette(QStringLiteral("restored"));
    });
    connect(&map, &MapView::terrainChanged, &map, [&] { events.append(QStringLiteral("terrain")); });
    connect(&map, &MapView::terrainZoomRangeChanged, &map, [&] { events.append(QStringLiteral("zoom")); });
    connect(&map, &MapView::terrainPaletteChanged, &map, [&] { events.append(QStringLiteral("palette")); });
    connect(&map, &MapView::terrainPalettesChanged, &map, [&] { events.append(QStringLiteral("palettes")); });
    map.setTerrainMode(MapView::Slope);
    QCOMPARE(events, QStringList({QStringLiteral("mode"), QStringLiteral("terrain"), QStringLiteral("zoom"),
                                  QStringLiteral("palette"), QStringLiteral("terrain"),
                                  QStringLiteral("palettes"), QStringLiteral("palette")}));
    QCOMPARE(map.terrainOpacity(), 42);
    QCOMPARE(map.terrainMinimumZoom(), 5);
    QCOMPARE(map.terrainMaximumZoom(), 18);
    QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("restored"));
}

void MapViewTest::terrainZoomRangeModel()
{
    MapView map;
    map.setTerrainMode(MapView::Altitude);
    map.setTerrainPalette(QStringLiteral("missing"));
    QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing"));
    QVERIFY(map.terrainPalette().isEmpty());
    QSignalSpy paletteChanged(&map, &MapView::terrainPaletteChanged);
    map.setTerrainMode(MapView::Slope);
    QCOMPARE(map.requestedTerrainPalette(), QString());
    QCOMPARE(paletteChanged.size(), 1);
    map.setTerrainMode(MapView::NoTerrain);
    QCOMPARE(map.terrainMinimumZoom(), 4);
    QCOMPARE(map.terrainMaximumZoom(), 17);
    map.setTerrainMinimumZoom(5);
    QCOMPARE(map.terrainMinimumZoom(), 5);
    map.setTerrainMaximumZoom(19);
    QCOMPARE(map.terrainMaximumZoom(), 19);
    map.setTerrainMaximumZoom(20);
    QCOMPARE(map.terrainMaximumZoom(), 19);
    map.setTerrainMinimumZoom(20);
    QCOMPARE(map.terrainMinimumZoom(), 5);
    map.setTerrainMaximumZoom(4);
    QCOMPARE(map.terrainMaximumZoom(), 19);
}

void MapChromeTest::restoresTerrainZoomAndMissingPalettes()
{
    MapView map;
    map.setTerrainMinimumZoom(5);
    map.setTerrainMaximumZoom(19);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    {
        MapSession session(map, settings, &profiles);
        map.setTerrainMode(MapView::Slope);
        map.setTerrainPalette(QStringLiteral("missing_slope"));
        map.setTerrainZoomRange(18, 19);
        map.setTerrainOpacity(42);
        QCOMPARE(map.terrainMinimumZoom(), 18);
        QCOMPARE(map.terrainMaximumZoom(), 19);
        map.setTerrainMode(MapView::Altitude);
        map.setTerrainPalette(QStringLiteral("missing_altitude"));
        QCOMPARE(map.terrainMaximumZoom(), 17);
        map.setTerrainZoomRange(5, 10);
        profiles.setActive(QStringLiteral("car"));
        QVERIFY(map.requestedTerrainPalette().isEmpty());
        QCOMPARE(map.terrainMinimumZoom(), 4);
        QCOMPARE(map.terrainMaximumZoom(), 17);
        map.setTerrainZoomRange(6, 12);
        map.setTerrainPalette(QStringLiteral("missing_car"));
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing_altitude"));
        QCOMPARE(map.terrainMinimumZoom(), 5);
        QCOMPARE(map.terrainMaximumZoom(), 10);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing_slope"));
        QCOMPARE(map.terrainMinimumZoom(), 18);
        QCOMPARE(map.terrainMaximumZoom(), 19);
    }
    MapView restored;
    settings.sync();
    QSettings reopened(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopened);
    MapSession restoredSession(restored, reopened, &reopenedProfiles);
    QCOMPARE(restored.terrainMinimumZoom(), 18);
    QCOMPARE(restored.terrainMaximumZoom(), 19);
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_slope"));
    QVERIFY(restored.terrainPalette().isEmpty());
    restored.setTerrainMode(MapView::Altitude);
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_altitude"));
    QVERIFY(restored.terrainPalette().isEmpty());
    reopenedProfiles.setActive(QStringLiteral("car"));
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_car"));
    QVERIFY(restored.terrainPalette().isEmpty());
    QCOMPARE(restored.terrainMinimumZoom(), 6);
    QCOMPARE(restored.terrainMaximumZoom(), 12);
}

void MapViewTest::terrainOpacityProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/terrainMode"), int(MapView::Slope));
    settings.setValue(QStringLiteral("map/terrainOpacity"), 41);
    ApplicationProfiles profiles(settings);
    {
        MapView map;
        MapSession session(map, settings, &profiles);
        QCOMPARE(map.terrainOpacity(), 41);
        map.setTerrainMode(MapView::Hillshade);
        QCOMPARE(map.terrainOpacity(), 100);
        map.setTerrainOpacity(64);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.terrainOpacity(), 41);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map.terrainOpacity(), 80);
        map.setTerrainOpacity(23);
        map.setTerrainMode(MapView::Hillshade);
        QCOMPARE(map.terrainOpacity(), 100);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.terrainOpacity(), 64);
    }
    settings.setValue(QStringLiteral("map/appearance/default/terrainOpacity/1"), 900);
    MapView restored;
    MapSession session(restored, settings, &profiles);
    QCOMPARE(restored.terrainMode(), MapView::Hillshade);
    QCOMPARE(restored.terrainOpacity(), 100);
    restored.setTerrainMode(MapView::Slope);
    QCOMPARE(restored.terrainOpacity(), 41);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(restored.terrainOpacity(), 23);

    QSettings deferred(directory.filePath(QStringLiteral("deferred.ini")), QSettings::IniFormat);
    deferred.setValue(QStringLiteral("map/terrainOpacity"), 37);
    {
        MapView map;
        MapSession session(map, deferred);
        QCOMPARE(map.terrainMode(), MapView::NoTerrain);
    }
    {
        MapView map;
        MapSession session(map, deferred);
        map.setTerrainMode(MapView::Altitude);
        QCOMPARE(map.terrainOpacity(), 37);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.terrainOpacity(), 80);
    }
    QSettings explicitValue(directory.filePath(QStringLiteral("explicit.ini")), QSettings::IniFormat);
    explicitValue.setValue(QStringLiteral("map/terrainOpacity"), 37);
    explicitValue.setValue(QStringLiteral("map/appearance/default/terrainOpacity/3"), 52);
    MapView explicitMap;
    MapSession explicitSession(explicitMap, explicitValue);
    explicitMap.setTerrainMode(MapView::Altitude);
    QCOMPARE(explicitMap.terrainOpacity(), 52);
    explicitMap.setTerrainMode(MapView::Slope);
    QCOMPARE(explicitMap.terrainOpacity(), 80);
}
