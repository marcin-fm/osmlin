#include <OsmAndCore/QtExtensions.h>

#include "RasterTest.h"
#include "RasterTestSupport.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
#include "map/raster/RasterLayerRenderer.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "settings/ApplicationProfiles.h"

#include <QByteArray>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/OnlineTileSources.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>

using namespace MapViewTestSupport;

namespace {
using RasterTestSupport::writeDatabase;
}

void RasterTest::reconcilesRasterRendererLayers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto makeSource = [&](const QString &name, QRgb color) {
        const auto root = directory.filePath(name);
        const auto tileDir = QDir(root).filePath(QStringLiteral("1/0"));
        if (!QDir().mkpath(tileDir))
            return QString();
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(color);
        return tile.save(QDir(tileDir).filePath(QStringLiteral("0.png.tile")), "PNG") ? root : QString();
    };
    const auto under = makeSource(QStringLiteral("under"), qRgb(0, 255, 0));
    const auto over = makeSource(QStringLiteral("over"), qRgb(255, 0, 0));
    const auto replacement = makeSource(QStringLiteral("replacement"), qRgb(0, 0, 255));
    QVERIFY(!under.isEmpty() && !over.isEmpty() && !replacement.isEmpty());

    MapView view;
    RasterSourceSelection selection(view);
    RasterLayerRenderer layers;
    const auto renderer = OsmAnd::createMapRenderer(OsmAnd::MapRendererClass::AtlasMapRenderer_OpenGL2plus);
    QVERIFY(renderer);
    QVERIFY(selection.setLocalRasterSource(MapView::UnderlayRaster, QUrl::fromLocalFile(under)));
    QVERIFY(selection.setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(over)));
    view.setRasterUnderlay(true);
    view.setRasterOverlay(true);
    view.setVectorOpacity(64);
    view.setOverlayOpacity(192);
    QVERIFY(layers.synchronize(selection, view, false));
    QVERIFY(layers.hasRasterLayer());
    layers.update(*renderer);
    auto state = renderer->getState();
    QVERIFY(state.mapLayersProviders.value(-1) == selection.localProviders()[MapView::UnderlayRaster]);
    QVERIFY(state.mapLayersProviders.value(1) == selection.localProviders()[MapView::OverlayRaster]);
    QCOMPARE(state.mapLayersConfigurations.value(0).opacityFactor, 64 / 255.0f);
    QCOMPARE(state.mapLayersConfigurations.value(1).opacityFactor, 192 / 255.0f);

    const auto oldOverlay = state.mapLayersProviders.value(1);
    QVERIFY(selection.setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(replacement)));
    QVERIFY(!layers.synchronize(selection, view, true));
    layers.updateIfPending(renderer.get());
    state = renderer->getState();
    QVERIFY(state.mapLayersProviders.value(1) != oldOverlay);
    QVERIFY(state.mapLayersProviders.value(1) == selection.localProviders()[MapView::OverlayRaster]);
    QVERIFY(state.mapLayersProviders.value(-1) == selection.localProviders()[MapView::UnderlayRaster]);

    view.setRasterUnderlay(false);
    QVERIFY(layers.synchronize(selection, view, true));
    layers.updateIfPending(renderer.get());
    state = renderer->getState();
    QVERIFY(!state.mapLayersProviders.contains(-1));
    QVERIFY(state.mapLayersProviders.contains(1));
    QCOMPARE(state.mapLayersConfigurations.value(0).opacityFactor, 63 / 255.0f);

    view.setRasterOverlay(false);
    QVERIFY(!layers.synchronize(selection, view, true));
    layers.updateIfPending(renderer.get());
    state = renderer->getState();
    QVERIFY(!layers.hasRasterLayer());
    QVERIFY(!state.mapLayersProviders.contains(-1));
    QVERIFY(!state.mapLayersProviders.contains(1));
    QCOMPARE(state.mapLayersConfigurations.value(0).opacityFactor, 1.0f);
    selection.setMapSource(MapView::OsmAndHd);
    QVERIFY(layers.synchronize(selection, view, true));
    layers.update(*renderer);
    const auto fallback = layers.baseProvider();
    QVERIFY(fallback);
    renderer->setMapLayerProvider(0, fallback);
    view.setRasterOverlay(true);
    QVERIFY(selection.setLocalRasterSource(MapView::OverlayRaster, {}));
    QVERIFY(!layers.synchronize(selection, view, true));
    layers.updateIfPending(renderer.get());
    QVERIFY(renderer->getState().mapLayersProviders.value(1) == fallback);
    layers.reset(renderer.get());
    QVERIFY(renderer->getState().mapLayersProviders.isEmpty());
}

void RasterTest::switchesPrimaryMapSourceWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previousCache = qgetenv("XDG_CACHE_HOME");
    const auto restoreCache = qScopeGuard([&previousCache] {
        if (previousCache.isNull())
            qunsetenv("XDG_CACHE_HOME");
        else
            qputenv("XDG_CACHE_HOME", previousCache);
    });
    QVERIFY(qputenv("XDG_CACHE_HOME", directory.path().toUtf8()));
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    const QPointF location(24.159547, 56.92607);
    const int zoom = 16;
    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const auto color = qRgb(205, 42, 166);
    QImage tile(512, 512, QImage::Format_RGB32);
    tile.fill(color);
    const auto tileCache = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath(QStringLiteral("tiles/") + OsmAnd::OnlineTileSources::BuiltInOsmAndHD);
    // Cover the viewport and nearby tiles the renderer may prefetch.
    for (int level = zoom - 3; level <= zoom + 1; ++level) {
        const int x = point.x >> (31 - level);
        const int y = point.y >> (31 - level);
        for (int dx = -3; dx <= 3; ++dx) {
            const auto column = QDir(tileCache).filePath(QStringLiteral("%1/%2").arg(level).arg(x + dx));
            QVERIFY(QDir().mkpath(column));
            for (int dy = -3; dy <= 3; ++dy)
                QVERIFY(tile.save(QDir(column).filePath(QStringLiteral("%1.tile").arg(y + dy)), "PNG"));
        }
    }
    const auto rasterDirectory = [&](const QString &name, QRgb fill) {
        const auto root = directory.filePath(name);
        QImage image(256, 256, QImage::Format_RGB32);
        image.fill(fill);
        for (int level = zoom - 3; level <= zoom + 1; ++level) {
            const int x = point.x >> (31 - level);
            const int y = point.y >> (31 - level);
            for (int dx = -3; dx <= 3; ++dx) {
                const auto column = QDir(root).filePath(QStringLiteral("%1/%2").arg(level).arg(x + dx));
                if (!QDir().mkpath(column))
                    return QString();
                for (int dy = -3; dy <= 3; ++dy)
                    if (!image.save(QDir(column).filePath(QStringLiteral("%1.png.tile").arg(y + dy)), "PNG"))
                        return QString();
            }
        }
        return root;
    };
    const auto basePath = rasterDirectory(QStringLiteral("base"), qRgb(20, 40, 220));
    const auto underPath = rasterDirectory(QStringLiteral("under"), qRgb(20, 220, 40));
    const auto overPath = rasterDirectory(QStringLiteral("over"), qRgb(220, 40, 20));
    QVERIFY(!basePath.isEmpty() && !underPath.isEmpty() && !overPath.isEmpty());

    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
        map->restoreMaps({fixture}, location, zoom);
        QTRY_COMPARE(map->zoom(), zoom);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_VERIFY(hasMapDetail(mapImage(window)));

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        const auto closeConfigureMap = [window] {
            auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
            return close && QMetaObject::invokeMethod(close, "trigger");
        };
        QTRY_VERIFY(item("rasterOverlay") && item("rasterOverlay")->isVisible());
        window->grabWindow();
        tap(item("rasterOverlay"));
        QTRY_VERIFY(map->rasterOverlay());
        QCOMPARE(map->overlayOpacity(), 100);
        QVERIFY(item("rasterOverlayOpacity")->isVisible());
        map->setOverlayOpacity(999);
        QCOMPARE(map->overlayOpacity(), 255);
        QVERIFY(closeConfigureMap());
        waitForLayers(window);
        QTRY_VERIFY(showsTrack(mapImage(window), color));

        map->setRasterLayersEnabled(false);
        const auto mapHasDetailWithoutTrack = [window, color] {
            const auto image = mapImage(window);
            return hasMapDetail(image) && !showsTrack(image, color);
        };
        QTRY_VERIFY(mapHasDetailWithoutTrack());
        QVERIFY(map->rasterOverlay());
        QCOMPARE(map->overlayOpacity(), 255);
        QCOMPARE(map->mapSource(), MapView::OfflineVector);
        map->setRasterLayersEnabled(true);
        QTRY_VERIFY(showsTrack(mapImage(window), color));

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(item("rasterUnderlay") && item("rasterUnderlay")->isVisible());
        window->grabWindow();
        tap(item("rasterOverlay"));
        QTRY_VERIFY(!map->rasterOverlay());
        QVERIFY(closeConfigureMap());
        waitForLayers(window);
        QTRY_VERIFY(mapHasDetailWithoutTrack());

        action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(item("rasterUnderlay") && item("rasterUnderlay")->isVisible());
        tap(item("rasterUnderlay"));
        QTRY_VERIFY(map->rasterUnderlay());
        QVERIFY(item("underlayPolygons")->isVisible());
        tap(item("underlayPolygons"));
        QTRY_VERIFY(map->underlayPolygons());
        map->setVectorOpacity(-1);
        QCOMPARE(map->vectorOpacity(), 0);
        QVERIFY(closeConfigureMap());
        waitForLayers(window);
        QTRY_VERIFY(showsTrack(mapImage(window), color));

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(item("mapSource1") && item("mapSource1")->isVisible());
        window->grabWindow();
        tap(item("mapSource1"));
        QTRY_COMPARE(map->mapSource(), MapView::OsmAndHd);
        QVERIFY(item("rasterOverlay")->isEnabled());
        QVERIFY(item("rasterUnderlay")->isEnabled());
        QVERIFY(closeConfigureMap());
        waitForLayers(window);
        QTRY_VERIFY(showsTrack(mapImage(window), color));
        QCOMPARE(map->openedMaps(), QList<QUrl>{fixture});
        QCOMPARE(map->zoom(), zoom);
        QVERIFY(QLineF(map->center(), location).length() < 0.00001);
        map->deactivateInstalledMap(fixture);
        QTRY_VERIFY(map->openedMaps().isEmpty());
        QVERIFY(map->mapAvailable());
        QVERIFY(showsTrack(mapImage(window), color));
        saveScreenshot(window, QStringLiteral("phone-online-map.png"));

        QVERIFY(map->setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(basePath)));
        QVERIFY(map->setLocalRasterSource(MapView::UnderlayRaster, QUrl::fromLocalFile(underPath)));
        QVERIFY(map->setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(overPath)));
        map->setMapSource(MapView::LocalRaster);
        map->setVectorOpacity(255);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(20, 40, 220)));
        map->setVectorOpacity(0);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(20, 220, 40)));
        map->setOverlayOpacity(255);
        map->setRasterOverlay(true);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(220, 40, 20)));
        saveScreenshot(window, QStringLiteral("phone-raster-layer-order.png"));
        map->setOverlayOpacity(128);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(120, 130, 30)));
        map->setRasterOverlay(false);
        map->setOverlayOpacity(255);
        map->setMapSource(MapView::OsmAndHd);
        map->setVectorOpacity(0);
    }
    QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().isEmpty());
    {
        QQmlApplicationEngine engine;
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        session.restore({});
        QCOMPARE(map->mapSource(), MapView::OsmAndHd);
        QVERIFY(map->rasterUnderlay() && map->underlayPolygons());
        QCOMPARE(map->overlayOpacity(), 255);
        QCOMPARE(map->vectorOpacity(), 0);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_COMPARE(map->zoom(), zoom);
        QVERIFY(QLineF(map->center(), location).length() < 0.00001);
        map->setMapSource(MapView::OfflineVector);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(20, 220, 40)));
        map->setRasterUnderlay(false);
        QTRY_VERIFY(!map->mapAvailable());
    }
    {
        QSettings scoped(directory.filePath(QStringLiteral("raster-profiles.ini")), QSettings::IniFormat);
        scoped.setValue(QStringLiteral("map/overlayOpacity"), 123);
        scoped.setValue(QStringLiteral("map/vectorOpacity"), 210);
        ApplicationProfiles profiles(scoped);
        MapView map;
        MapSession session(map, scoped, &profiles);
        QCOMPARE(map.overlayOpacity(), 123);
        QCOMPARE(map.vectorOpacity(), 210);
        map.setOverlayOpacity(50);
        map.setVectorOpacity(60);
        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(map.overlayOpacity(), 123);
        QCOMPARE(map.vectorOpacity(), 210);
        map.setOverlayOpacity(70);
        map.setVectorOpacity(80);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.overlayOpacity(), 50);
        QCOMPARE(map.vectorOpacity(), 60);
        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(map.overlayOpacity(), 70);
        QCOMPARE(map.vectorOpacity(), 80);
        QCOMPARE(scoped.value(QStringLiteral("map/overlayOpacity")).toInt(), 123);
        QCOMPARE(scoped.value(QStringLiteral("map/vectorOpacity")).toInt(), 210);
    }
}

void RasterTest::opensLocalRasterSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto png = RasterTestSupport::pngTile(QColor(Qt::cyan).rgb());
    QVERIFY(!png.isEmpty());

    constexpr int zoom = 12;
    constexpr int x = 373, y = 2061;
    const auto verify = [&](const std::shared_ptr<LocalRasterSource> &source, const QString &title) {
        QVERIFY(source);
        QCOMPARE(source->title(), title);
        QCOMPARE(int(source->getMinZoom()), zoom);
        QCOMPARE(int(source->getMaxZoom()), zoom + 1);
        QCOMPARE(source->initialZoom(), zoom);
        QCOMPARE(source->getTileSize(), 256u);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(zoom);
        request.tileId.x = x;
        request.tileId.y = y;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(data);
        const auto raster = std::dynamic_pointer_cast<OsmAnd::IRasterMapLayerProvider::Data>(data);
        QVERIFY(raster && raster->images.value(0));
        QCOMPARE(raster->images.value(0)->width(), 256);
        ++request.tileId.y;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
        --request.tileId.y;
        request.zoom = OsmAnd::ZoomLevel(zoom - 1);
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
    };
    for (const bool bigPlanet : {false, true}) {
        const auto path = directory.filePath(bigPlanet ? QStringLiteral("BigPlanet.sqlitedb")
                                                       : QStringLiteral("Simple.sqlitedb"));
        QVERIFY(writeDatabase(path, png, x, y, zoom, bigPlanet));
        QFile database(path);
        QVERIFY(database.open(QIODevice::ReadOnly));
        const auto before = database.readAll();
        verify(LocalRasterSource::open(path), QStringLiteral("Offline tiles"));
        QVERIFY(database.seek(0));
        QCOMPARE(database.readAll(), before);
    }
    for (const bool bigPlanet : {false, true}) {
        const auto path = directory.filePath(bigPlanet ? QStringLiteral("empty-big.sqlitedb")
                                                       : QStringLiteral("empty-simple.sqlitedb"));
        QVERIFY(writeDatabase(path, png, x, y, zoom, bigPlanet));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("empty-raster"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("DELETE FROM tiles")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("empty-raster"));
        const auto source = LocalRasterSource::open(path);
        QVERIFY(source);
        QCOMPARE(int(source->getMinZoom()), zoom);
        QCOMPARE(int(source->getMaxZoom()), zoom + 1);
        QCOMPARE(source->initialZoom(), 0);
        QCOMPARE(source->getTileSize(), 256u);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(zoom);
        request.tileId.x = x;
        request.tileId.y = y;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("corrupt-raster"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("INSERT INTO tiles(x,y,z,image) VALUES(1,1,1,X'00')")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("corrupt-raster"));
        QVERIFY(!LocalRasterSource::open(path));
    }

    const auto tileDirectory = directory.filePath(QStringLiteral("Survey"));
    QVERIFY(QDir().mkpath(tileDirectory + QStringLiteral("/12/373")));
    QVERIFY(MapDownloadFixtures::writeFile(tileDirectory + QStringLiteral("/.metainfo"),
                                          "[ext]\n.png\n[min_zoom]\n12\n[max_zoom]\n13\n"));
    QVERIFY(MapDownloadFixtures::writeFile(tileDirectory + QStringLiteral("/12/373/2061.png.tile"), png));
    verify(LocalRasterSource::open(tileDirectory), QStringLiteral("Survey"));
    const auto invalid = directory.filePath(QStringLiteral("Invalid.sqlitedb"));
    QVERIFY(MapDownloadFixtures::writeFile(invalid, "not a database"));
    QVERIFY(!LocalRasterSource::open(invalid));
    const auto malformed = directory.filePath(QStringLiteral("malformed.sqlitedb"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("malformed-raster"));
        db.setDatabaseName(malformed);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles(x, y, z)")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("malformed-raster"));
    QVERIFY(!LocalRasterSource::open(malformed));
    const auto queryError = directory.filePath(QStringLiteral("query-error.sqlitedb"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("query-error-raster"));
        db.setDatabaseName(queryError);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE VIEW tiles AS SELECT 1 AS x, 1 AS y, 1 AS z, X'00' AS image WHERE abs(-9223372036854775808) > 0")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("query-error-raster"));
    QVERIFY(!LocalRasterSource::open(queryError));
    QVERIFY(!LocalRasterSource::open(directory.path()));

    // Failed opens must not poison a later read-only reopen of a valid source.
    const auto reopenPath = directory.filePath(QStringLiteral("reopen.sqlitedb"));
    QVERIFY(writeDatabase(reopenPath, png, x, y, zoom, false));
    QFile reopenFile(reopenPath);
    QVERIFY(reopenFile.open(QIODevice::ReadOnly));
    const auto original = reopenFile.readAll();
    reopenFile.close();
    verify(LocalRasterSource::open(reopenPath), QStringLiteral("Offline tiles"));
    QVERIFY(!LocalRasterSource::open(invalid));
    QVERIFY(!LocalRasterSource::open(malformed));
    QVERIFY(!LocalRasterSource::open(queryError));
    const auto missing = directory.filePath(QStringLiteral("missing.sqlitedb"));
    QVERIFY(!QFile::exists(missing));
    QVERIFY(!LocalRasterSource::open(missing));
    QVERIFY(!QFile::exists(missing));
    verify(LocalRasterSource::open(reopenPath), QStringLiteral("Offline tiles"));
    QVERIFY(reopenFile.open(QIODevice::ReadOnly));
    QCOMPARE(reopenFile.readAll(), original);
    reopenFile.close();

    // An exclusive rollback-journal lock denies even a read-only schema query.
    const auto connectionName = QStringLiteral("locked-read-raster");
    {
        const auto removeConnection = qScopeGuard([&] { QSqlDatabase::removeDatabase(connectionName); });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(reopenPath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("PRAGMA journal_mode=DELETE")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toString().toLower(), QStringLiteral("delete"));
        query.finish();
        QVERIFY(query.exec(QStringLiteral("BEGIN EXCLUSIVE")));
        QVERIFY(!LocalRasterSource::open(reopenPath));
        QVERIFY(query.exec(QStringLiteral("ROLLBACK")));
        verify(LocalRasterSource::open(reopenPath), QStringLiteral("Offline tiles"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void RasterTest::preservesRasterSelectionTransitions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto png = RasterTestSupport::pngTile(QColor(Qt::green).rgb());
    QVERIFY(!png.isEmpty());
    const auto path = directory.filePath(QStringLiteral("source.sqlitedb"));
    QVERIFY(writeDatabase(path, png, 373, 2061, 12, true));
    const QUrl id(QStringLiteral("plugin-raster:/example/source"));
    const QVariantList entries{QVariantMap{{QStringLiteral("url"), id},
                                          {QStringLiteral("path"), path}}};
    QStringList events;
    QList<QUrl> suspendedAtLocalSignal;
    QList<QString> savedAtLocalSignal;
    MapView map;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapSession session(map, settings);
    connect(&map, &MapView::localRasterSourcesChanged, &map, [&] { events << QStringLiteral("local"); });
    connect(&map, &MapView::localRasterSourcesChanged, &map, [&] {
        suspendedAtLocalSignal << map.suspendedPluginRasterSource(MapView::BaseRaster);
        savedAtLocalSignal << settings.value(QStringLiteral("map/localBaseSource")).toString();
    });
    connect(&map, &MapView::onlineRasterSourcesChanged, &map, [&] { events << QStringLiteral("online"); });
    connect(&map, &MapView::mapSourceChanged, &map, [&] { events << QStringLiteral("map"); });
    connect(&map, &MapView::suspendedPluginRasterSourcesChanged, &map, [&] { events << QStringLiteral("suspended"); });
    map.setPluginRasterSources(QStringLiteral("example"), entries);
    QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, id));
    map.setMapSource(MapView::LocalRaster);
    events.clear();
    suspendedAtLocalSignal.clear();
    savedAtLocalSignal.clear();
    QVERIFY(!map.setLocalRasterSource(MapView::BaseRaster, QUrl(QStringLiteral("plugin-raster:/example/missing"))));
    QVERIFY(!map.setOnlineRasterSource(MapView::OverlayRaster, nullptr, QStringLiteral("missing")));
    QCOMPARE(events, QStringList());
    QCOMPARE(map.localRasterSource(MapView::BaseRaster), id);
    QCOMPARE(map.mapSource(), MapView::LocalRaster);
    map.setPluginRasterSources(QStringLiteral("example"), {});
    QCOMPARE(events, (QStringList{QStringLiteral("map"), QStringLiteral("local"), QStringLiteral("suspended")}));
    QCOMPARE(suspendedAtLocalSignal, (QList<QUrl>{QUrl()}));
    QCOMPARE(savedAtLocalSignal, (QList<QString>{QString()}));
    QCOMPARE(settings.value(QStringLiteral("map/suspendedPluginBase")).toString(), id.toString());
    QCOMPARE(map.mapSource(), MapView::OfflineVector);
    QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), id);
    QVERIFY(map.suspendedPluginBaseActive());
    events.clear();
    map.setPluginRasterSources(QStringLiteral("example"), entries);
    QCOMPARE(events, (QStringList{QStringLiteral("suspended"), QStringLiteral("local"), QStringLiteral("map")}));
    QCOMPARE(map.localRasterSource(MapView::BaseRaster), id);
    QCOMPARE(map.mapSource(), MapView::LocalRaster);
    QVERIFY(!map.suspendedPluginBaseActive());
    map.setPluginRasterSources(QStringLiteral("example"), {});
    events.clear();
    QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(path)));
    QCOMPARE(events, (QStringList{QStringLiteral("suspended"), QStringLiteral("local")}));
    QVERIFY(map.suspendedPluginRasterSource(MapView::BaseRaster).isEmpty());
    QVERIFY(!map.suspendedPluginBaseActive());
    map.setPluginRasterSources(QStringLiteral("example"), entries);
    QCOMPARE(map.localRasterSource(MapView::BaseRaster), QUrl::fromLocalFile(path));
    QCOMPARE(map.mapSource(), MapView::OfflineVector);
}

void RasterTest::showsLocalRasterWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr QRgb color = qRgb(153, 208, 112);
    const auto png = RasterTestSupport::pngTile(color);
    QVERIFY(!png.isEmpty());
    const auto path = directory.filePath(QStringLiteral("Survey tiles.sqlitedb"));
    QVERIFY(writeDatabase(path, png, 373, 2061, 12, true));
    const auto file = QUrl::fromLocalFile(path);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        auto *touch = QTest::createTouchDevice();
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
        tap(item("localRasterSource"));
        QTRY_VERIFY(item("chooseRasterDatabase") && item("chooseRasterDatabase")->isVisible());
        auto *dialog = window->findChild<QObject *>(QStringLiteral("rasterSourceDialog"));
        QVERIFY(dialog);
        // Supply the same URL passed by the platform file picker, independent of desktop portals.
        QVERIFY(QMetaObject::invokeMethod(dialog, "useSource", Q_ARG(QVariant, QUrl::fromLocalFile(
            directory.filePath(QStringLiteral("missing.sqlitedb"))))));
        QTRY_VERIFY(item("rasterSourceError") && item("rasterSourceError")->isVisible());
        QCOMPARE(map->mapSource(), MapView::OfflineVector);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "choose", Q_ARG(QVariant, int(MapView::OverlayRaster))));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item("chooseRasterDatabase") && item("chooseRasterDatabase")->isVisible());
        QTRY_VERIFY(item("rasterSourceError") && !item("rasterSourceError")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(dialog, "useSource", Q_ARG(QVariant, file)));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(map->localRasterSource(MapView::OverlayRaster), file);
        QVERIFY(map->rasterOverlay());
        QCOMPARE(map->mapSource(), MapView::OfflineVector);
        QVERIFY(map->localRasterSource(MapView::BaseRaster).isEmpty());
        map->setRasterOverlay(false);
        QVERIFY(QMetaObject::invokeMethod(dialog, "choose", Q_ARG(QVariant, int(MapView::BaseRaster))));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item("chooseRasterDatabase") && item("chooseRasterDatabase")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(dialog, "useSource", Q_ARG(QVariant, file)));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
        QTRY_COMPARE(map->localBaseTitle(), QStringLiteral("Offline tiles"));
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), color));
        QCOMPARE(map->openedMaps().size(), 0);
        QCOMPARE(map->zoom(), 12);
        saveScreenshot(window, QStringLiteral("phone-local-raster.png"));
        QVERIFY(map->setLocalRasterSource(MapView::UnderlayRaster, file));
        QVERIFY(map->setLocalRasterSource(MapView::OverlayRaster, file));
        QVERIFY(!map->setLocalRasterSource(MapView::BaseRaster, QUrl(QStringLiteral("https://example.org/tiles"))));
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), file);
    }
    {
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        session.restore();
        QCOMPARE(map->mapSource(), MapView::LocalRaster);
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), file);
        QCOMPARE(map->localRasterSource(MapView::OverlayRaster), file);
        QCOMPARE(map->localRasterSource(MapView::UnderlayRaster), file);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), color));
        map->setRasterUnderlay(true);
map->setMapSource(MapView::OfflineVector);
QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), color));
        map->setMapSource(MapView::LocalRaster);
    }
    QVERIFY(QFile::remove(path));
    MapView missing;
    MapSession missingSession(missing, settings);
    missingSession.restore();
    QCOMPARE(missing.mapSource(), MapView::OfflineVector);
    QVERIFY(missing.localBaseTitle().isEmpty());
    // An unavailable removable source must survive unrelated source changes.
    const auto replacement = directory.filePath(QStringLiteral("replacement.sqlitedb"));
    QVERIFY(writeDatabase(replacement, png, 373, 2061, 12, true));
    QVERIFY(missing.setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(replacement)));
    QCOMPARE(settings.value(QStringLiteral("map/localBaseSource")).toString(), path);
    QCOMPARE(settings.value(QStringLiteral("map/localUnderlaySource")).toString(), path);
    QVERIFY(!missing.setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(path)));
    QCOMPARE(missing.localRasterSource(MapView::OverlayRaster), QUrl::fromLocalFile(replacement));
    QVERIFY(writeDatabase(path, png, 373, 2061, 12, true));
    MapView reconnected;
    MapSession reconnectedSession(reconnected, settings);
    QCOMPARE(reconnected.localRasterSource(MapView::BaseRaster), file);
    QCOMPARE(reconnected.localRasterSource(MapView::UnderlayRaster), file);
    QCOMPARE(reconnected.mapSource(), MapView::LocalRaster);
}

void RasterTest::managesOnlineRasterCatalog()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto xml = directory.filePath(QStringLiteral("catalog.xml"));
    const auto installed = directory.filePath(QStringLiteral("settings/sources.xml"));
    const auto cache = directory.filePath(QStringLiteral("tiles"));
    const QByteArray valid =
        "<tile_source name=\"Survey\" url_template=\"https://tiles.example/{z}/{x}/{y}.png\"/>";
    auto writeCatalog = [&](const QByteArray &body) {
        return MapDownloadFixtures::writeFile(xml, "<tile_sources>" + body + "</tile_sources>");
    };
    QCOMPARE(OsmAnd::OnlineTileSources::parseRandoms(QStringLiteral("003-005")),
             (QList<QString>{QStringLiteral("3"), QStringLiteral("4"), QStringLiteral("5")}));
    QCOMPARE(OsmAnd::OnlineTileSources::parseRandoms(QStringLiteral("005-003")),
             (QList<QString>{QStringLiteral("005"), QStringLiteral("003")}));
    {
        QVERIFY(writeCatalog(
            "<tile_source name=\"Random range\" randoms=\"100-102\" url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"
            "<tile_source name=\"Random list\" randoms=\"a,b-d\" url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"
            "<tile_source name=\"Descending numeric\" randoms=\"005-003\" url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"
            "<tile_source name=\"Descending mixed case\" randoms=\"z-A\" url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"
            "<tile_source name=\"Random limit\" randoms=\"0-999,0-999,0-999,0-999,0-95\" "
            "url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"
            "<tile_source name=\"Random over limit\" randoms=\"0-999,0-999,0-999,0-999,0-96\" "
            "url_template=\"https://{rnd}.example/{z}/{x}/{y}\"/>"));
        OnlineRasterSources randomSources(directory.filePath(QStringLiteral("random.xml")), cache, QUrl::fromLocalFile(xml));
        randomSources.refresh();
        QTRY_VERIFY(!randomSources.loading());
        QVERIFY2(randomSources.error().isEmpty(), qPrintable(randomSources.error()));
        QCOMPARE(randomSources.rowCount(), 5);
        QVERIFY(!randomSources.install(QStringLiteral("Random over limit")));
        QVERIFY(randomSources.install(QStringLiteral("Random limit")));
        const auto limitProvider = randomSources.provider(QStringLiteral("Random limit"));
        QVERIFY(limitProvider);
        QCOMPARE(limitProvider->_tileSource->randomsArray.size(), 4096);
        for (const auto &name : {QStringLiteral("Random range"), QStringLiteral("Random list")}) {
            QVERIFY(randomSources.install(name));
            const auto randomProvider = randomSources.provider(name);
            QVERIFY(randomProvider);
            const auto tileSource = randomProvider->_tileSource;
            const auto hosts = name == QStringLiteral("Random range")
                ? QList<QString>{QStringLiteral("100"), QStringLiteral("101"), QStringLiteral("102")}
                : QList<QString>{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")};
            QCOMPARE(tileSource->randomsArray, hosts);
            for (int x = 0; x < 3; ++x) {
                for (int y = 0; y < 3; ++y) {
                    const auto url = OsmAnd::OnlineRasterMapLayerProvider::buildUrlToLoad(
                        tileSource->urlToLoad, tileSource->randomsArray, x, y, OsmAnd::ZoomLevel(3));
                    QCOMPARE(QUrl(url).host(), hosts.at((x + y) % hosts.size()) + QStringLiteral(".example"));
                }
            }
        }
        for (const auto &name : {QStringLiteral("Descending numeric"), QStringLiteral("Descending mixed case")}) {
            QVERIFY(randomSources.install(name));
            const auto provider = randomSources.provider(name);
            QVERIFY(provider);
            const auto hosts = name == QStringLiteral("Descending numeric")
                ? QList<QString>{QStringLiteral("005"), QStringLiteral("003")}
                : QList<QString>{QStringLiteral("z"), QStringLiteral("A")};
            QCOMPARE(provider->_tileSource->randomsArray, hosts);
            for (int x = 0; x < 3; ++x) {
                for (int y = 0; y < 3; ++y) {
                    const auto url = OsmAnd::OnlineRasterMapLayerProvider::buildUrlToLoad(
                        provider->_tileSource->urlToLoad, provider->_tileSource->randomsArray,
                        x, y, OsmAnd::ZoomLevel(3));
                    QCOMPARE(QUrl(url).host(), hosts.at((x + y) % hosts.size()).toLower() + QStringLiteral(".example"));
                }
            }
        }
    }
    QVERIFY(writeCatalog(valid + valid +
        "<tile_source name=\"Invalid rule\" rule=\"unsupported\" url_template=\"https://tiles.example/\"/>"
        "<tile_source name=\"Invalid min zoom\" min_zoom=\"99\" url_template=\"https://tiles.example/\"/>"
        "<tile_source name=\"Invalid URL\" url_template=\"file:///home/tiles/{x}.png\"/>"
        "<tile_source name=\"Excessive random expansion\" randoms=\"0-999,0-999,0-999,0-999,0-999\" "
        "url_template=\"https://{rnd}.example/{z}\"/>"
        "<tile_source name=\"Invalid letter range\" randoms=\"Z-a\" url_template=\"https://{rnd}.example/{z}\"/>"
        "<tile_source name=\"Invalid randoms\" randoms=\"0000000000-9999999999\" "
        "url_template=\"https://{rnd}.example/{z}\"/>"));
    OnlineRasterSources sources(installed, cache, QUrl::fromLocalFile(xml));
    sources.refresh();
    QTRY_VERIFY(!sources.loading());
    QVERIFY2(sources.error().isEmpty(), qPrintable(sources.error()));
    QCOMPARE(sources.rowCount(), 1);
    const auto installedRole = sources.roleNames().key("installed");
    QCOMPARE(sources.data(sources.index(0), installedRole).toBool(), false);
    QVERIFY(!sources.provider(QStringLiteral("Survey")));
    QVERIFY(!sources.install(QStringLiteral("Invalid URL")));
    QVERIFY(sources.install(QStringLiteral("Survey")));
    QCOMPARE(sources.data(sources.index(0), installedRole).toBool(), true);
    QCOMPARE(sources.installedSources().size(), 1);
    QCOMPARE(sources.installedSources().first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("Survey"));
    auto provider = sources.provider(QStringLiteral("Survey"));
    QVERIFY(provider);
    QCOMPARE(sources.provider(QStringLiteral("Survey")), provider);
    // The catalog retains only a weak reference; no renderer or tile request
    // has acquired this provider.
    std::weak_ptr<OsmAnd::OnlineRasterMapLayerProvider> released = provider;
    provider.reset();
    QVERIFY(released.expired());
    provider = sources.provider(QStringLiteral("Survey"));
    QVERIFY(provider);
    QCOMPARE(sources.provider(QStringLiteral("Survey")), provider);

    for (const auto &invalid : {QByteArray("<tile_sources>") + valid,
                                QByteArray(530000, 'x'),
                                QByteArray("<!DOCTYPE tile_sources><tile_sources>") + valid + "</tile_sources>"}) {
        QVERIFY(MapDownloadFixtures::writeFile(xml, invalid));
        sources.refresh();
        QTRY_VERIFY(!sources.loading());
        QVERIFY(!sources.error().isEmpty());
        QCOMPARE(sources.rowCount(), 1);
        QCOMPARE(sources.provider(QStringLiteral("Survey")), provider);
    }

    OnlineRasterSources restored(installed, cache, QUrl::fromLocalFile(xml));
    QCOMPARE(restored.rowCount(), 1);
    QCOMPARE(restored.installedSources().size(), 1);
    QCOMPARE(restored.data(restored.index(0), installedRole).toBool(), true);
    QVERIFY(restored.provider(QStringLiteral("Survey")));
    QVERIFY(writeCatalog(valid));
    OnlineRasterSources blocked(directory.path(), cache, QUrl::fromLocalFile(xml));
    blocked.refresh();
    QTRY_VERIFY(!blocked.loading());
    QVERIFY(!blocked.install(QStringLiteral("Survey")));
    QVERIFY(!blocked.error().isEmpty());
    QVERIFY(!blocked.provider(QStringLiteral("Survey")));

    // Android distinguishes zero (expire immediately) from a missing or
    // negative expiration (never). Imported offline tiles remain independent.
    QVERIFY(writeCatalog(
        "<tile_source name=\"Immediate\" expiration_time_minutes=\"0\" url_template=\"https://tiles.example/{z}\"/>"
        "<tile_source name=\"Timed\" expiration_time_minutes=\"2\" url_template=\"https://tiles.example/{z}\"/>"
        "<tile_source name=\"Never\" expiration_time_minutes=\"-1\" url_template=\"https://tiles.example/{z}\"/>"
        "<tile_source name=\"Default\" url_template=\"https://tiles.example/{z}\"/>"));
    OnlineRasterSources expiry(directory.filePath(QStringLiteral("expiry.xml")), cache, QUrl::fromLocalFile(xml));
    expiry.refresh();
    QTRY_VERIFY(!expiry.loading());
    for (const auto &name : {QStringLiteral("Immediate"), QStringLiteral("Timed"),
                             QStringLiteral("Never"), QStringLiteral("Default")})
        QVERIFY(expiry.install(name));
    QCOMPARE(expiry.provider(QStringLiteral("Immediate"))->_tileSource->expirationTimeMillis, 0L);
    QCOMPARE(expiry.provider(QStringLiteral("Timed"))->_tileSource->expirationTimeMillis, 120000L);
    QCOMPARE(expiry.provider(QStringLiteral("Never"))->_tileSource->expirationTimeMillis, -1L);
    QCOMPARE(expiry.provider(QStringLiteral("Default"))->_tileSource->expirationTimeMillis, -1L);
    OnlineRasterSources expiryRestored(directory.filePath(QStringLiteral("expiry.xml")), cache);
    QCOMPARE(expiryRestored.provider(QStringLiteral("Immediate"))->_tileSource->expirationTimeMillis, 0L);

    QImage cachedTile(256, 256, QImage::Format_RGB32);
    cachedTile.fill(Qt::cyan);
    OsmAnd::IRasterMapLayerProvider::Request request;
    request.zoom = OsmAnd::ZoomLevel(5);
    request.tileId.x = 1;
    request.tileId.y = 1;
    request.cacheOnly = true;
    for (const auto &name : {QStringLiteral("Immediate"), QStringLiteral("Never")}) {
        const auto tileProvider = expiry.provider(name);
        const auto tilePath = QDir(tileProvider->localCachePath).filePath(QStringLiteral("5/1/1.tile"));
        QVERIFY(QDir().mkpath(QFileInfo(tilePath).absolutePath()));
        QVERIFY(cachedTile.save(tilePath, "PNG"));
        QFile tileFile(tilePath);
        QVERIFY(tileFile.open(QIODevice::ReadWrite));
        QVERIFY(tileFile.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-120), QFileDevice::FileModificationTime));
        tileFile.close();
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(tileProvider->obtainData(request, data));
        QCOMPARE(bool(data), name == QStringLiteral("Never"));
        QVERIFY(QFile::exists(tilePath));
    }
}

void RasterTest::rendersOnlineRasterWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr QRgb color = qRgb(153, 208, 112);
    const auto png = RasterTestSupport::pngTile(color);
    QVERIFY(!png.isEmpty());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QByteArray> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, header = QByteArray()]() mutable {
                header += socket->readAll();
                if (!header.contains("\r\n\r\n"))
                    return;
                requests.append(header);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(png.size()) + "\r\n\r\n" + png);
                socket->disconnectFromHost();
            });
        }
    });
    const auto xml = directory.filePath(QStringLiteral("catalog.xml"));
    QVERIFY(MapDownloadFixtures::writeFile(xml,
        "<tile_sources><tile_source name=\"Survey\" url_template=\"http://127.0.0.1:"
        + QByteArray::number(server.serverPort()) + "/{z}/{x}/{y}.png\" min_zoom=\"2\" max_zoom=\"18\" "
        "referer=\"https://tiles.example/\" user_agent=\"osmlin-test\"/></tile_sources>"));
    OnlineRasterSources catalog(directory.filePath(QStringLiteral("installed.xml")),
                                directory.filePath(QStringLiteral("cache")), QUrl::fromLocalFile(xml));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&catalog)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, nullptr, &catalog);
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        auto *touch = QTest::createTouchDevice();
        const auto tap = [&](const QString &name) {
            auto *item = sceneItem(window->contentItem(), name);
            QVERIFY2(item && item->isVisible(), qPrintable(name));
            const auto center = sceneCenter(item);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        const auto baseRow = QStringLiteral("onlineRasterSource");
        const auto sourceRow = QStringLiteral("onlineRasterSource-Survey");
        const auto visible = [&](const QString &name) {
            const auto *item = sceneItem(window->contentItem(), name);
            return item && item->isVisible();
        };
        QTRY_VERIFY(visible(baseRow));
        tap(baseRow);
        QTRY_VERIFY(visible(sourceRow));
        saveScreenshot(window, QStringLiteral("phone-online-raster-catalog.png"));
        tap(sourceRow);
        QTRY_COMPARE(map->mapSource(), MapView::OnlineRaster);
        QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Survey"));
        QTRY_VERIFY(!visible(sourceRow));
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), color));
        QVERIFY(std::any_of(requests.cbegin(), requests.cend(), [](const QByteArray &request) {
            const auto lower = request.toLower();
            return lower.startsWith("get /2/") && lower.contains("\r\nreferer: https://tiles.example/\r\n")
                && lower.contains("\r\nuser-agent: osmlin-test\r\n");
        }));
        saveScreenshot(window, QStringLiteral("phone-online-raster.png"));
        QVERIFY(!map->rasterUnderlay());
        QVERIFY(QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        auto *dialog = window->findChild<QObject *>(QStringLiteral("onlineSourcesDialog"));
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "choose", Q_ARG(QVariant, int(MapView::UnderlayRaster))));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(visible(sourceRow));
        tap(sourceRow);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(map->onlineUnderlayTitle(), QStringLiteral("Survey"));
        QVERIFY(map->rasterUnderlay());
        QCOMPARE(map->mapSource(), MapView::OnlineRaster);
        QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Survey"));
        QVERIFY(!map->setOnlineRasterSource(MapView::UnderlayRaster, &catalog, QStringLiteral("Unknown")));
        QCOMPARE(map->onlineUnderlayTitle(), QStringLiteral("Survey"));
    }
    MapView restored;
    MapSession session(restored, settings, nullptr, &catalog);
    QCOMPARE(restored.mapSource(), MapView::OnlineRaster);
    QCOMPARE(restored.onlineBaseTitle(), QStringLiteral("Survey"));
    QCOMPARE(restored.onlineUnderlayTitle(), QStringLiteral("Survey"));
    QVERIFY(restored.rasterUnderlay());
    QVERIFY(restored.setOnlineRasterSource(MapView::BaseRaster, nullptr, {}));
    QCOMPARE(restored.mapSource(), MapView::OfflineVector);
}
