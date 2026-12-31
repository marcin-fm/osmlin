#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MapComboTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/TerrainGeoTiffFixture.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "offline-maps/MapDownloads.h"

#include <QByteArray>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPointF>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QtMath>
#include <QUrl>
#include <QVector>
#include <QtTest>

#include <OsmAndCore/GeoTiffCollection.h>
#include <OsmAndCore/Map/SqliteHeightmapTileProvider.h>
#include <gdal_priv.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

using namespace MapViewTestSupport;

namespace {
bool showsTerrainRamp(const QImage &image, Qt::GlobalColor expected)
{
    if (!hasMapDetail(image))
        return false;

    // Both ends of the red-to-green ramp suppress blue, unlike the old magenta palette.
    int matches = 0;
    int samples = 0;
    for (int y = 0; y < image.height(); y += 3) {
        for (int x = 0; x < image.width(); x += 3) {
            const auto pixel = image.pixel(x, y);
            const int dominant = expected == Qt::green ? qGreen(pixel) : qRed(pixel);
            const int other = expected == Qt::green ? qRed(pixel) : qGreen(pixel);
            if (dominant > other && dominant > qBlue(pixel) + 40 && qBlue(pixel) < 120)
                ++matches;
            ++samples;
        }
    }
    return matches > samples / 2;
}

bool waitForStableTerrainRamp(QQuickWindow *window, QImage &stableFrame,
                              std::initializer_list<QImage> excluded, Qt::GlobalColor expected)
{
    QElapsedTimer timer;
    timer.start();
    int consecutiveMatches = 0;
    while (timer.elapsed() < 12000) {
        const auto frame = changedMapImage(window, excluded);
        if (showsTerrainRamp(frame, expected)) {
            stableFrame = frame;
            if (++consecutiveMatches == 3)
                return true;
        } else {
            consecutiveMatches = 0;
        }
        QTest::qWait(100);
    }
    return false;
}

}

void MapViewTest::readsGeoTiffElevation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("elevation.tif"));
    GDALAllRegister();
    constexpr int width = 512;
    constexpr int margin = 16;
    constexpr double earthHalf = 20037508.342789244;
    constexpr double tileSpan = 2 * earthHalf / 512;
    constexpr double spacing = tileSpan / (width - 2 * margin);
    // Tile (256, 256) at zoom 9 starts at the Web Mercator origin.
    double transform[] = {-margin * spacing, spacing, 0, margin * spacing, 0, -spacing};
    writeTerrainGeoTiff(path, width, transform,
                        [](int x, int y) { return 100.0f + x + y * 0.5f; });
    if (QTest::currentTestFailed())
        return;

    auto collection = std::make_shared<OsmAnd::GeoTiffCollection>(false);
    collection->addFile(path);
    constexpr uint32_t tileSize = 67;
    OsmAnd::SqliteHeightmapTileProvider provider(collection, tileSize);
    OsmAnd::IMapElevationDataProvider::Request request;
    request.tileId.x = 256;
    request.tileId.y = 256;
    request.zoom = OsmAnd::ZoomLevel9;
    std::shared_ptr<OsmAnd::IMapElevationDataProvider::Data> data;
    QVERIFY(provider.obtainElevationData(request, data, nullptr));
    QVERIFY(data);
    QCOMPARE(data->size, tileSize);
    QVERIFY(data->pRawData);
    float minimum = std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::lowest();
    for (uint32_t y = 0; y < data->size; ++y) {
        const auto row = reinterpret_cast<const float *>(
            reinterpret_cast<const char *>(data->pRawData) + y * data->rowLength);
        for (uint32_t x = 0; x < data->size; ++x) {
            QVERIFY(std::isfinite(row[x]));
            minimum = std::min(minimum, row[x]);
            maximum = std::max(maximum, row[x]);
        }
    }
    QVERIFY(minimum >= 100.0f);
    QVERIFY(maximum <= 867.0f);
    QVERIFY(maximum - minimum > 100.0f);
}

namespace {
constexpr int terrainWidth = 512;

void writeRollingTerrain(const QString &path, const QPointF &location)
{
    constexpr double radius = 6378137.0;
    const double centerX = radius * qDegreesToRadians(location.x());
    const double centerY = radius * std::asinh(std::tan(qDegreesToRadians(location.y())));
    constexpr double spacing = 5;
    double transform[] = {centerX - terrainWidth * spacing / 2, spacing, 0,
                          centerY + terrainWidth * spacing / 2, 0, -spacing};
    writeTerrainGeoTiff(path, terrainWidth, transform,
                        [](int x, int y) -> float {
                            return 220 + 160 * std::sin(x / 60.0) + 60 * std::cos(y / 30.0);
                        });
}

void copyLevelTerrain(const QString &path, const QString &secondPath)
{
    QVERIFY(QFile::copy(path, secondPath));
    std::unique_ptr<GDALDataset, decltype(&GDALClose)> second(
        static_cast<GDALDataset *>(GDALOpen(QFile::encodeName(secondPath).constData(), GA_Update)), GDALClose);
    QVERIFY(second);
    QVector<float> height(terrainWidth * terrainWidth, 900.0f);
    QCOMPARE(second->GetRasterBand(1)->RasterIO(GF_Write, 0, 0, terrainWidth, terrainWidth, height.data(),
        terrainWidth, terrainWidth, GDT_Float32, 0, 0, nullptr), CE_None);
}
}

namespace {
const QString terrainStorageKey = QStringLiteral("storage/data");

template<typename Exercise>
void withRestoredTerrainStorage(QSettings &settings, Exercise exercise)
{
    settings.setFallbacksEnabled(false);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    const bool present = settings.contains(terrainStorageKey);
    const auto previous = settings.value(terrainStorageKey);
    QSettings::Status restored = QSettings::AccessError;
    {
        const auto restore = qScopeGuard([&] {
            if (present)
                settings.setValue(terrainStorageKey, previous);
            else
                settings.remove(terrainStorageKey);
            settings.sync();
            restored = settings.status();
        });
        exercise();
    }

    QSettings reader(settings.fileName(), settings.format());
    reader.setFallbacksEnabled(false);
    reader.sync();
    const auto actual = reader.value(terrainStorageKey);
    const bool matches = reader.contains(terrainStorageKey) == present
        && actual.metaType() == previous.metaType() && actual == previous;
    qInfo() << "terrain storage prior present" << present << "restore" << restored
            << "read" << reader.status() << "matches" << matches;
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(restored, QSettings::NoError);
    QCOMPARE(reader.status(), QSettings::NoError);
    QVERIFY(matches);
}
}

void MapViewTest::restoresTerrainStorageAfterEarlyReturn()
{
    QTemporaryDir root(QDir::tempPath() + "/terrain-lookup-XXXXXX");
    QVERIFY(root.isValid());
    for (const bool present : {false, true}) {
        QSettings fixture(root.filePath(present ? "present.ini" : "absent.ini"), QSettings::IniFormat);
        fixture.setFallbacksEnabled(false);
        if (present)
            fixture.setValue(terrainStorageKey, root.filePath("original"));
        fixture.sync();
        QCOMPARE(fixture.status(), QSettings::NoError);
        QCOMPARE(fixture.contains(terrainStorageKey), present);
        withRestoredTerrainStorage(fixture, [&] {
            fixture.setValue(terrainStorageKey, root.filePath("temporary"));
            fixture.sync();
            QCOMPARE(fixture.status(), QSettings::NoError);
            if (fixture.value(terrainStorageKey).toString() == root.filePath("temporary"))
                return;
            QFAIL("The temporary storage value was not set");
        });
        if (QTest::currentTestFailed())
            return;
    }
}

void MapViewTest::refreshesTerrainPaletteFromAmbientStorage()
{
    QTemporaryDir root(QDir::tempPath() + "/terrain-lookup-XXXXXX");
    QVERIFY(root.isValid());
    const auto amber = root.filePath("amber");
    const auto blue = root.filePath("blue");
    const auto text = [](const QString &path) {
        return path.endsWith("amber") ? QByteArray("0 255 191 0\n1000 255 255 255\n")
                                      : QByteArray("0 0 0 255\n1000 255 255 255\n");
    };
    for (const auto &path : {amber, blue}) {
        const auto directory = path + "/color-palette";
        QVERIFY(QDir().mkpath(directory));
        for (const auto &name : QStringList{QFileInfo(path).fileName(), "common"}) {
            QFile file(directory + "/height_" + name + ".txt");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(file.write(text(path)), text(path).size());
            QVERIFY(file.flush());
        }
    }

    // The test launcher isolates user settings. Never restore an inherited value as a user override.
    const auto &key = terrainStorageKey;
    QSettings ambient;
    withRestoredTerrainStorage(ambient, [&] {
        QSettings sessionFile(root.filePath("map.ini"), QSettings::IniFormat);
        const auto sessionData = root.filePath("session");
        sessionFile.setValue(key, sessionData);
        sessionFile.setValue("map/terrainMode", int(MapView::Altitude));
        MapView map;
        const auto catalog = [&] {
            QStringList keys;
            for (const auto &row : map.terrainPalettes())
                keys.append(row.toMap().value("key").toString());
            keys.sort();
            return keys;
        };
        const QStringList amberKeys{"", "amber", "common"};
        ambient.setValue(key, amber);
        ambient.sync();
        QCOMPARE(ambient.status(), QSettings::NoError);
        {
            MapSession session(map, sessionFile);
            QCOMPARE(catalog(), amberKeys);
            map.setTerrainPalette("common");
            QCOMPARE(map.terrainPalette(), QStringLiteral("common"));
            QCOMPARE(map.terrainPaletteText(), QString::fromUtf8(text(amber)));

            ambient.setValue(key, blue);
            ambient.sync();
            QCOMPARE(ambient.status(), QSettings::NoError);
            map.refreshTerrainPalettes();
            QCOMPARE(catalog(), (QStringList{"", "blue", "common"}));
            QCOMPARE(map.terrainPalette(), QStringLiteral("common"));
            QCOMPARE(map.terrainPaletteText(), QString::fromUtf8(text(blue)));
        }
        sessionFile.sync();
        QCOMPARE(sessionFile.status(), QSettings::NoError);
        QCOMPARE(sessionFile.value(key).toString(), sessionData);
        ambient.setValue(key, amber);
        ambient.sync();
        QCOMPARE(ambient.status(), QSettings::NoError);
        map.refreshTerrainPalettes();
        QCOMPARE(catalog(), amberKeys);
        QCOMPARE(map.terrainPalette(), QStringLiteral("common"));
        QCOMPARE(map.terrainPaletteText(), QString::fromUtf8(text(amber)));
    });
}

void MapViewTest::rendersTerrainOverlayWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previousDataHome = qgetenv("XDG_DATA_HOME");
    const auto restoreDataHome = qScopeGuard([&] {
        if (previousDataHome.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previousDataHome);
    });
    qputenv("XDG_DATA_HOME", QFile::encodeName(directory.path()));
    const QDir data(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QVERIFY(data.mkpath(QStringLiteral("color-palette")));
    const auto writePalette = [&data](const QString &name,
                                      const QByteArray &colors = QByteArray("0 230 20 180\n1000 230 20 180\nnv 0 0 0 0\n")) {
        QFile palette(data.filePath(QStringLiteral("color-palette/") + name));
        if (!palette.open(QIODevice::WriteOnly))
            return false;
        return palette.write(colors) == colors.size() && palette.flush();
    };
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    QVERIFY(writePalette(QStringLiteral("hillshade_main_without_companion.txt")));
    QVERIFY(writePalette(QStringLiteral("slope_broken.txt"), QByteArray("not a palette\n")));
    const auto path = directory.filePath(QStringLiteral("elevation.tif"));
    const QPointF location(24.159547, 56.92607);
    writeRollingTerrain(path, location);
    if (QTest::currentTestFailed())
        return;

    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto downloadsPath = directory.filePath(QStringLiteral("downloads"));
    QVERIFY(QDir().mkpath(downloadsPath));
    MapDownloads downloads(downloadsPath);
    const auto installed = QDir(downloadsPath).filePath(QStringLiteral("installed.tif"));
    QVERIFY(QFile::copy(path, installed));
    QStringList timingFiles;
    for (int i = 0; i < 11; ++i) {
        const auto file = QDir(downloadsPath).filePath(QStringLiteral("timing-%1.tif").arg(i));
        QVERIFY(QFile::copy(path, file));
        timingFiles.append(file);
    }
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    const QUrl elevation = QUrl::fromLocalFile(path);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(map->setTerrainFiles({elevation, elevation}));
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});
    QVERIFY(!map->setTerrainFiles({elevation, base}));
    QVERIFY(!map->setTerrainFiles({QUrl(QStringLiteral("https://example.test/elevation.tif"))}));
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});

    map->restoreMaps({base}, location, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{base});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    const auto plain = mapImage(window);

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QElapsedTimer pageTimer;
    pageTimer.start();
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    qInfo() << "terrain benchmark configure page ready ms" << pageTimer.elapsed();
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch, false);
    QElapsedTimer terrainTimer;
    terrainTimer.start();
    QVERIFY(tap(QStringLiteral("terrainOverlay")));
    auto *terrainDialog = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    QTRY_VERIFY(terrainDialog && terrainDialog->property("opened").toBool());
    qInfo() << "terrain benchmark dialog ready ms" << terrainTimer.elapsed();
    auto *mode = MapComboTouch::waitForControl(window, QStringLiteral("terrainMode"));
    QVERIFY(mode);
    QCOMPARE(mode->property("displayText").toString(), QStringLiteral("Off"));
    auto *downloadButton = sceneItem(window->contentItem(), QStringLiteral("useDownloadedElevationFiles"));
    QVERIFY(downloadButton);
    QTRY_VERIFY(downloadButton->isEnabled());
    QVERIFY(terrainDialog && QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    for (const auto &file : timingFiles)
        QVERIFY(QFile::remove(file));
    QVERIFY(QFile::remove(installed));
    QVERIFY(tap(QStringLiteral("terrainOverlay")));
    QTRY_VERIFY(terrainDialog->property("opened").toBool());
    QTRY_VERIFY(!downloadButton->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    QVERIFY(QFile::copy(path, installed));
    QVERIFY(tap(QStringLiteral("terrainOverlay")));
    QTRY_VERIFY(terrainDialog->property("opened").toBool());
    QTRY_VERIFY(downloadButton->isEnabled());
    QVERIFY(tap(QStringLiteral("useDownloadedElevationFiles")));
    QTRY_COMPARE(map->terrainFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QVERIFY(QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    QVERIFY(QFile::remove(installed));
    QVERIFY(tap(QStringLiteral("terrainOverlay")));
    QTRY_VERIFY(terrainDialog->property("opened").toBool());
    QTRY_VERIFY(!downloadButton->isEnabled());
    QVERIFY(map->setTerrainFiles({elevation}));
    QVERIFY(MapComboTouch::select(window, touch, QStringLiteral("terrainMode"),
                                  QStringLiteral("terrainMode3"), 3));
    QTRY_COMPARE(map->terrainMode(), MapView::Altitude);
    QCOMPARE(mode->property("displayText").toString(), QStringLiteral("Altitude"));
    QCOMPARE(map->terrainOpacity(), 80);
    QVERIFY(tap(QStringLiteral("terrainAppearance")));
    auto *appearance = window->findChild<QObject *>(QStringLiteral("terrainAppearanceDialog"));
    QTRY_VERIFY(appearance && appearance->property("opened").toBool());
    auto *palette = MapComboTouch::waitForControl(window, QStringLiteral("terrainPalette"));
    QVERIFY(palette);
    QCOMPARE(palette->property("displayText").toString(), QStringLiteral("Default"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom")));
    auto *minimumZoom = sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom"));
    auto *maximumZoom = sceneItem(window->contentItem(), QStringLiteral("terrainMaximumZoom"));
    QVERIFY(minimumZoom && maximumZoom);
    const auto tapSpinIncrement = [&](QQuickItem *control) -> bool {
        auto *up = control->property("up").value<QObject *>();
        auto *indicator = up ? qobject_cast<QQuickItem *>(up->property("indicator").value<QObject *>()) : nullptr;
        if (!indicator || !indicator->isVisible() || !indicator->isEnabled())
            return false;
        QRectF previousRect;
        int stableSamples = 0;
        for (int sample = 0; sample < 30 && stableSamples < 3; ++sample) {
            QTest::qWait(100);
            const auto currentRect = indicator->mapRectToScene(indicator->boundingRect());
            stableSamples = !currentRect.isEmpty() && currentRect == previousRect ? stableSamples + 1 : 0;
            previousRect = currentRect;
        }
        if (stableSamples < 3)
            return false;
        const auto point = indicator->mapToScene(indicator->boundingRect().center()).toPoint();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    const int initialMaximumZoom = map->terrainMaximumZoom();
    QVERIFY(tapSpinIncrement(maximumZoom));
    QTRY_COMPARE(map->terrainMaximumZoom(), initialMaximumZoom + 1);
    QCOMPARE(map->terrainOpacity(), 80);
    const int initialMinimumZoom = map->terrainMinimumZoom();
    QVERIFY(tapSpinIncrement(minimumZoom));
    QTRY_COMPARE(map->terrainMinimumZoom(), initialMinimumZoom + 1);
    QCOMPARE(map->terrainOpacity(), 80);
    QVERIFY(MapComboTouch::select(window, touch, QStringLiteral("terrainPalette"),
                                  QStringLiteral("terrainPaletteOptiontest_magenta"), QStringLiteral("test_magenta")));
    QTRY_COMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    // Inserting an earlier entry moves the selected palette without changing its key.
    QVERIFY(writePalette(QStringLiteral("height_amber.txt")));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(palette->property("count").toInt(), 3);
    QCOMPARE(palette->property("displayText").toString(), QStringLiteral("Test magenta"));
    QVERIFY(QFile::remove(data.filePath(QStringLiteral("color-palette/height_amber.txt"))));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(palette->property("count").toInt(), 2);
    QCOMPARE(palette->property("displayText").toString(), QStringLiteral("Test magenta"));
    QVERIFY(tap(QStringLiteral("editTerrainPalette")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainPaletteText")));
    auto *paletteEditor = sceneItem(window->contentItem(), QStringLiteral("terrainPaletteText"));
    QVERIFY(paletteEditor);
    const auto originalPaletteText = paletteEditor->property("text").toString();
    paletteEditor->setProperty("text", QStringLiteral("invalid"));
    QVERIFY(tap(QStringLiteral("saveTerrainPalette")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainPaletteError"))->isVisible());
    QCOMPARE(map->terrainPaletteText(), originalPaletteText);
    paletteEditor->setProperty("text", originalPaletteText + QStringLiteral("# edited\n"));
    QVERIFY(tap(QStringLiteral("saveTerrainPalette")));
    QTRY_COMPARE(map->terrainPaletteText(), originalPaletteText + QStringLiteral("# edited\n"));
    auto *editorDialog = window->findChild<QObject *>(QStringLiteral("terrainPaletteEditor"));
    QTRY_VERIFY(editorDialog && !editorDialog->property("visible").toBool());
    map->setTerrainOpacity(43);
    saveScreenshot(window, QStringLiteral("phone-terrain-settings.png"));
    QVERIFY(appearance && QMetaObject::invokeMethod(appearance, "close"));
    QTRY_VERIFY(!appearance->property("visible").toBool());
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->terrainOpacity(), 80);
    QCOMPARE(map->terrainMinimumZoom(), initialMinimumZoom);
    QCOMPARE(map->terrainMaximumZoom(), initialMaximumZoom);
    QVERIFY(tap(QStringLiteral("terrainAppearance")));
    QTRY_VERIFY(appearance->property("opened").toBool());
    QCOMPARE(palette->property("displayText").toString(), QStringLiteral("Default"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom")));
    map->setTerrainZoomRange(initialMinimumZoom + 1, initialMaximumZoom + 1);
    map->setTerrainPalette(QStringLiteral("test_magenta"));
    QVERIFY(appearance && QMetaObject::invokeMethod(appearance, "applied"));
    QVERIFY(terrainDialog && QMetaObject::invokeMethod(terrainDialog, "close"));
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(hasMapDetail(changedMapImage(window, {plain})));
    QTest::qWait(300);
    const auto altitudeImage = changedMapImage(window, {plain});
    QVERIFY(hasMapDetail(altitudeImage));
    saveScreenshot(window, QStringLiteral("phone-terrain-altitude.png"));
    // Alternate two covered sources repeatedly: each replacement must render
    // its own data rather than retaining tiles from the previous provider.
    const auto secondPath = directory.filePath(QStringLiteral("elevation-second.tif"));
    copyLevelTerrain(path, secondPath);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"),
                         QByteArray("0 230 20 20\n1000 20 230 20\nnv 0 0 0 0\n")));
    map->refreshTerrainPalettes();
    QTRY_VERIFY(!changedMapImage(window, {altitudeImage, plain}).isNull());
    QImage firstSourceImage;
    QVERIFY(waitForStableTerrainRamp(window, firstSourceImage, {altitudeImage, plain}, Qt::red));
    const QUrl secondElevation = QUrl::fromLocalFile(secondPath);
    QImage expectedSecondImage;
    for (int i = 0; i < 3; ++i) {
        QVERIFY(map->setTerrainFiles({secondElevation}));
        QTRY_VERIFY(!changedMapImage(window, {firstSourceImage, plain}).isNull());
        QImage secondSourceImage;
        QVERIFY(waitForStableTerrainRamp(window, secondSourceImage, {firstSourceImage, plain}, Qt::green));
        if (i == 0) {
            expectedSecondImage = secondSourceImage;
            saveScreenshot(window, QStringLiteral("phone-terrain-second-source.png"));
        } else {
            QTRY_COMPARE(mapImage(window), expectedSecondImage);
        }
        QVERIFY(map->setTerrainFiles({elevation}));
        QTRY_COMPARE(mapImage(window), firstSourceImage);
    }
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(mapImage(window), altitudeImage);
    // Editing an installed file in place must replace the native cached provider.
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"),
                         QByteArray("0 20 230 30\n1000 20 230 30\nnv 0 0 0 0\n")));
    map->refreshTerrainPalettes();
    QTRY_VERIFY(!changedMapImage(window, {altitudeImage, plain}).isNull());
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(mapImage(window), altitudeImage);
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"), QByteArray("invalid\n")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->requestedTerrainPalette(), QStringLiteral("test_magenta"));
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(map->terrainPalette(), QString());
    QTRY_VERIFY(!changedMapImage(window, {altitudeImage, plain}).isNull());
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    QSignalSpy paletteListChanged(map, &MapView::terrainPalettesChanged);
    QVERIFY(QFile::remove(data.filePath(QStringLiteral("color-palette/height_test_magenta.txt"))));
    map->refreshTerrainPalettes();
    QCOMPARE(paletteListChanged.size(), 1);
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->terrainPalettes().size(), 1);
    profiles.setActive(QStringLiteral("car"));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->terrainPalette(), QString());
    {
        MapView reconstructed;
        MapSession reconstructedSession(reconstructed, settings, &profiles);
        QCOMPARE(reconstructed.requestedTerrainPalette(), QStringLiteral("test_magenta"));
        QCOMPARE(reconstructed.terrainPalette(), QString());
        QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
        reconstructed.refreshTerrainPalettes();
        QCOMPARE(reconstructed.terrainPalette(), QStringLiteral("test_magenta"));
    }
    map->refreshTerrainPalettes();
    QCOMPARE(paletteListChanged.size(), 2);
    QCOMPARE(map->terrainPalettes().size(), 2);
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    QVERIFY(QFile::remove(data.filePath(QStringLiteral("color-palette/height_test_magenta.txt"))));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    map->setTerrainPalette(QString());
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    map->setTerrainPalette(QStringLiteral("test_magenta"));

    map->setTopographyEnabled(false);
    QTRY_COMPARE(mapImage(window), plain);
    QCOMPARE(map->terrainMode(), MapView::Altitude);
    QCOMPARE(map->terrainOpacity(), 80);
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});
    map->setTopographyEnabled(true);
    QTRY_VERIFY(!changedMapImage(window, {plain}).isNull());

    map->setTerrainOpacity(0);
    QTRY_COMPARE(mapImage(window), plain);
    map->setTerrainMode(MapView::Hillshade);
    QCOMPARE(map->terrainOpacity(), 100);
    QCOMPARE(map->terrainPalettes().size(), 1);
    map->setTerrainPalette(QStringLiteral("without_companion"));
    QVERIFY(map->terrainPalette().isEmpty());
    QTRY_VERIFY(!changedMapImage(window, {plain}).isNull());
    QTest::qWait(300);
    const auto hillshadeImage = changedMapImage(window, {plain, altitudeImage});
    QVERIFY(hasMapDetail(hillshadeImage));
    saveScreenshot(window, QStringLiteral("phone-terrain-hillshade.png"));
    map->setTerrainMode(MapView::Slope);
    QTRY_VERIFY(!changedMapImage(window, {plain, altitudeImage, hillshadeImage}).isNull());
    map->setTerrainOpacity(54);

    MapView restored;
    MapSession restoredSession(restored, settings);
    QCOMPARE(restored.terrainMode(), MapView::Slope);
    QCOMPARE(restored.terrainOpacity(), 54);
    QCOMPARE(restored.terrainFiles(), QList<QUrl>{elevation});
    QVERIFY(map->setTerrainFiles({}));
    QTRY_COMPARE(mapImage(window), plain);
}
