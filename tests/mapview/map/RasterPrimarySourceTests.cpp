#include <OsmAndCore/QtExtensions.h>

#include "RasterTest.h"
#include "MapComboTouch.h"
#include "RasterTestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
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
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/OnlineTileSources.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>

using namespace MapViewTestSupport;

namespace {
using RasterTestSupport::writeDatabase;

QQuickWindow *rasterWindow(QQmlApplicationEngine &engine)
{
    const auto roots = engine.rootObjects();
    auto *window = roots.size() == 1 ? qobject_cast<QQuickWindow *>(roots.constFirst()) : nullptr;
    if (!window) {
        qWarning() << "Raster window expected one QQuickWindow root; root count:" << roots.size();
        return nullptr;
    }
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showMaximized();
    return window;
}
}

namespace {
// Cover the viewport and nearby tiles the renderer may prefetch.
bool writeViewportTiles(const QString &root, const QPointF &location, int zoom, QRgb color,
                        int size, const QString &suffix)
{
    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    QImage tile(size, size, QImage::Format_RGB32);
    tile.fill(color);
    for (int level = zoom - 3; level <= zoom + 1; ++level) {
        const int x = point.x >> (31 - level);
        const int y = point.y >> (31 - level);
        for (int dx = -3; dx <= 3; ++dx) {
            const auto column = QDir(root).filePath(QStringLiteral("%1/%2").arg(level).arg(x + dx));
            if (!QDir().mkpath(column))
                return false;
            for (int dy = -3; dy <= 3; ++dy)
                if (!tile.save(QDir(column).filePath(QString::number(y + dy) + suffix), "PNG"))
                    return false;
        }
    }
    return true;
}

bool showsRasterColor(QQuickWindow *window, QRgb color)
{
    return showsTrack(mapImage(window), color);
}

bool showsVectorDetail(QQuickWindow *window, QRgb overlay)
{
    const auto image = mapImage(window);
    return hasMapDetail(image) && !showsTrack(image, overlay);
}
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
    settings.setValue(QStringLiteral("map/source"), int(MapView::OfflineVector));
    settings.sync();
    const QPointF location(24.159547, 56.92607);
    const int zoom = 16;
    const auto color = qRgb(205, 42, 166);
    const auto tileCache = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath(QStringLiteral("tiles/") + OsmAnd::OnlineTileSources::BuiltInOsmAndHD);
    QVERIFY(writeViewportTiles(tileCache, location, zoom, color, 512, QStringLiteral(".tile")));
    const auto rasterDirectory = [&](const QString &name, QRgb fill) {
        const auto root = directory.filePath(name);
        return writeViewportTiles(root, location, zoom, fill, 256, QStringLiteral(".png.tile")) ? root : QString();
    };
    const auto basePath = rasterDirectory(QStringLiteral("base"), qRgb(20, 40, 220));
    const auto underPath = rasterDirectory(QStringLiteral("under"), qRgb(20, 220, 40));
    const auto overPath = rasterDirectory(QStringLiteral("over"), qRgb(220, 40, 20));
    QVERIFY(!basePath.isEmpty() && !underPath.isEmpty() && !overPath.isEmpty());

    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        auto *window = rasterWindow(engine);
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
        QVERIFY(layersReady(window));
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        QSignalSpy sourceChanges(map, &MapView::mapSourceChanged);
        QVERIFY(sourceChanges.isValid());
        const auto closeConfigureMap = [window] {
            auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
            return close && QMetaObject::invokeMethod(close, "trigger");
        };
        const auto checkSources = [&] {
            auto *offline = item("mapSource0");
            auto *local = item("localRasterSource");
            QVERIFY(offline && local);
            for (auto *choice : {offline, local}) {
                auto *label = choice->property("contentItem").value<QQuickItem *>();
                QVERIFY(label && label->isVisible());
                QCOMPARE(label->property("text").toString(), choice->property("text").toString() + QStringLiteral(" — All profiles"));
            }
            QVERIFY(offline->property("checked").toBool());
            QVERIFY(!local->property("checked").toBool());
            QCOMPARE(map->mapSource(), MapView::OfflineVector);
            QVERIFY(settings.contains(QStringLiteral("map/source")));
            QCOMPARE(settings.value(QStringLiteral("map/source")).toInt(), int(MapView::OfflineVector));
            QCOMPARE(sourceChanges.size(), 0);
        };
        checkSources();
        for (int attempt = 0; attempt < 2; ++attempt) {
            checkSources();
            QVERIFY(MapComboTouch::tapConfigurationEntry(window, touch, QStringLiteral("localRaster"),
                                                        QStringLiteral("localRasterSource")));
            auto *dialog = window->findChild<QObject *>(QStringLiteral("rasterSourceDialog"));
            QTRY_VERIFY(dialog && dialog->property("opened").toBool());
            const auto originalSize = window->size();
            const QSize size = attempt ? QSize(580, 258) : QSize(360, 640);
            window->resize(size);
            QTRY_COMPARE(window->size(), size);
            QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
            QTRY_VERIFY(RasterTestSupport::chooserContained(window, dialog));
            QTRY_VERIFY(RasterTestSupport::actionReachable(dialog, item("chooseRasterDatabase")));
            QTRY_VERIFY(RasterTestSupport::actionReachable(dialog, item("chooseRasterFolder")));
            QTRY_VERIFY(RasterTestSupport::actionReachable(dialog, item("resetRasterSource")));
            saveScreenshot(window, attempt ? QStringLiteral("landscape-local-chooser.png")
                                           : QStringLiteral("portrait-local-chooser.png"));
            auto *scope = item("rasterSelectionScope");
            QVERIFY(scope && scope->isVisible());
            QCOMPARE(scope->property("text").toString(), QStringLiteral("Selection applies to all profiles."));
            if (attempt == 0)
                QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
            else
                QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!dialog->property("visible").toBool());
            window->resize(originalSize);
            QTRY_COMPARE(window->size(), originalSize);
            QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
            QTRY_VERIFY(item("mapSource0") && item("localRasterSource"));
            checkSources();
            QVERIFY(closeConfigureMap());
            QVERIFY(layersReady(window));
            QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
            QVERIFY(layersReady(window));
            checkSources();
        }
        QTRY_VERIFY(item("rasterOverlay") && item("rasterOverlay")->isVisible());
        window->grabWindow();
        QVERIFY(MapComboTouch::tapConfigurationEntry(window, touch, QStringLiteral("rasterLayers"),
                                                    QStringLiteral("rasterOverlay")));
        QTRY_VERIFY(map->rasterOverlay());
        QCOMPARE(map->overlayOpacity(), 100);
        QVERIFY(item("rasterOverlayOpacity")->isVisible());
        map->setOverlayOpacity(999);
        QCOMPARE(map->overlayOpacity(), 255);
        QVERIFY(closeConfigureMap());
        QVERIFY(layersReady(window));
        QTRY_VERIFY(showsRasterColor(window, color));

        map->setRasterLayersEnabled(false);
        QTRY_VERIFY(showsVectorDetail(window, color));
        QVERIFY(map->rasterOverlay());
        QCOMPARE(map->overlayOpacity(), 255);
        QCOMPARE(map->mapSource(), MapView::OfflineVector);
        map->setRasterLayersEnabled(true);
        QTRY_VERIFY(showsRasterColor(window, color));

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(item("rasterUnderlay") && item("rasterUnderlay")->isVisible());
        window->grabWindow();
        QVERIFY(MapComboTouch::tapConfigurationEntry(window, touch, QStringLiteral("rasterLayers"),
                                                    QStringLiteral("rasterOverlay")));
        QTRY_VERIFY(!map->rasterOverlay());
        QVERIFY(closeConfigureMap());
        QVERIFY(layersReady(window));
        QTRY_VERIFY(showsVectorDetail(window, color));

        action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(item("rasterUnderlay") && item("rasterUnderlay")->isVisible());
        QVERIFY(MapComboTouch::tapConfigurationEntry(window, touch, QStringLiteral("rasterLayers"),
                                                    QStringLiteral("rasterUnderlay")));
        QTRY_VERIFY(map->rasterUnderlay());
        QVERIFY(item("underlayPolygons")->isVisible());
        QVERIFY(MapComboTouch::tapConfigurationEntry(window, touch, QStringLiteral("rasterLayers"),
                                                    QStringLiteral("underlayPolygons")));
        QTRY_VERIFY(map->underlayPolygons());
        map->setVectorOpacity(-1);
        QCOMPARE(map->vectorOpacity(), 0);
        QVERIFY(closeConfigureMap());
        QVERIFY(layersReady(window));
        QTRY_VERIFY(showsRasterColor(window, color));

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(item("mapSource1") && item("mapSource1")->isVisible());
        window->grabWindow();
        QVERIFY(CheckedTouch::tapControl(window, touch, item("mapSource1")));
        QTRY_COMPARE(map->mapSource(), MapView::OsmAndHd);
        QCOMPARE(sourceChanges.size(), 1);
        QVERIFY(item("rasterOverlay")->isEnabled());
        QVERIFY(item("rasterUnderlay")->isEnabled());
        QVERIFY(closeConfigureMap());
        QVERIFY(layersReady(window));
        QTRY_VERIFY(showsRasterColor(window, color));
        QCOMPARE(map->openedMaps(), QList<QUrl>{fixture});
        QCOMPARE(map->zoom(), zoom);
        QVERIFY(QLineF(map->center(), location).length() < 0.00001);
        map->deactivateInstalledMap(fixture);
        QTRY_VERIFY(map->openedMaps().isEmpty());
        QVERIFY(map->mapAvailable());
        QVERIFY(showsRasterColor(window, color));
        saveScreenshot(window, QStringLiteral("phone-online-map.png"));

        QVERIFY(map->setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(basePath)));
        QVERIFY(map->setLocalRasterSource(MapView::UnderlayRaster, QUrl::fromLocalFile(underPath)));
        QVERIFY(map->setLocalRasterSource(MapView::OverlayRaster, QUrl::fromLocalFile(overPath)));
        map->setMapSource(MapView::LocalRaster);
        map->setVectorOpacity(255);
        QTRY_VERIFY(showsRasterColor(window, qRgb(20, 40, 220)));
        map->setVectorOpacity(0);
        QTRY_VERIFY(showsRasterColor(window, qRgb(20, 220, 40)));
        map->setOverlayOpacity(255);
        map->setRasterOverlay(true);
        QTRY_VERIFY(showsRasterColor(window, qRgb(220, 40, 20)));
        saveScreenshot(window, QStringLiteral("phone-raster-layer-order.png"));
        map->setOverlayOpacity(128);
        QTRY_VERIFY(showsRasterColor(window, qRgb(120, 130, 30)));
        map->setRasterOverlay(false);
        map->setOverlayOpacity(255);
        map->setMapSource(MapView::OsmAndHd);
        map->setVectorOpacity(0);
    }
    QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().isEmpty());
    {
        QQmlApplicationEngine engine;
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        auto *window = rasterWindow(engine);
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
        QTRY_VERIFY(showsRasterColor(window, qRgb(20, 220, 40)));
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
