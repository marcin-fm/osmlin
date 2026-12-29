#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"
#include <OsmAndCore/Map/BillboardRasterMapSymbol.h>

#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapMarkerTest::hitTestsPointedAndCenteredPins()
{
    using MapRenderPrimitives::pinHitDistanceSquared;
    const double radiusSquared = 27 * 27;
    const OsmAnd::PointI tip{100, 100};
    QVERIFY(pinHitDistanceSquared(tip, {100, 100}, 1.5, true) < radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 67}, 1.5, true) < radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {130, 67}, 1.5, true) > radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 35}, 1.5, true) > radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 133}, 1.5, true) > radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 67}, 1.5, false) > radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 100}, 1.5, false) < radiusSquared);
    QVERIFY(pinHitDistanceSquared(tip, {100, 67}, 1.5, true)
            < pinHitDistanceSquared({125, 100}, {100, 67}, 1.5, true));
}

void MapMarkerTest::anchorsPointedPinAtCoordinate()
{
    const auto collection = std::make_shared<OsmAnd::MapMarkersCollection>();
    const auto image = MarkerArtwork::placePin(1.5, Qt::blue);
    OsmAnd::MapMarkerBuilder builder;
    MapRenderPrimitives::anchorPlacePin(builder, 1.5);
    const auto marker = builder.setPinIcon(image).buildAndAddToCollection(collection);
    const auto group = marker->createSymbolsGroup(0);
    QVERIFY(group);
    QVERIFY(!group->symbols.isEmpty());
    const auto symbol = std::dynamic_pointer_cast<OsmAnd::BillboardRasterMapSymbol>(group->symbols.first());
    QVERIFY(symbol);
    QCOMPARE(symbol->offset.x, 0);
    QCOMPARE(symbol->offset.y, -27);

    const auto dot = MarkerArtwork::locationDot(1.5);
    const auto centered = MapRenderPrimitives::addCenteredPin(collection, 2, {123, 456}, 0, dot);
    const auto centeredGroup = centered->createSymbolsGroup(0);
    const auto centeredSymbol = std::dynamic_pointer_cast<OsmAnd::BillboardRasterMapSymbol>(centeredGroup->symbols.first());
    QVERIFY(centeredSymbol);
    QCOMPARE(centeredSymbol->offset.y, 0);
}

void MapMarkerTest::rendersFavoritePinAtMapCenter()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = testMap();
    const QPointF center(24.159547, 56.92607);
    map->restoreMaps({fixture}, center, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const QColor color(QStringLiteral("#12da34"));
    const auto pinPixels = [&] {
        const auto frame = window->grabWindow();
        if (frame.isNull())
            return -1;
        const auto scale = frame.devicePixelRatio();
        const auto target = sceneCenter(map) * scale;
        // A 30 logical pixel pin plus a small margin for rounding.
        const int radius = qCeil(18 * scale);
        const QRect area(target - QPoint(radius, radius), target + QPoint(radius, radius));
        if (!frame.rect().contains(area))
            return -1;
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); ++y) {
            for (int x = area.left(); x <= area.right(); ++x) {
                const auto pixel = frame.pixelColor(x, y);
                if (qAbs(pixel.red() - color.red()) < 5 && qAbs(pixel.green() - color.green()) < 5
                    && qAbs(pixel.blue() - color.blue()) < 5)
                    ++count;
            }
        }
        return count;
    };

    QCOMPARE(pinPixels(), 0);
    const QVariantMap appearance{{QStringLiteral("color"), color.name()}};
    QVERIFY(favorites.addFavorite(QStringLiteral("Pier"), QStringLiteral("Walks"), center, {}, {}, appearance));
    QTRY_VERIFY(pinPixels() >= 30);
    QVERIFY(favorites.remove(0));
    QTRY_COMPARE(pinPixels(), 0);
    QVERIFY(hasMapDetail(mapImage(window)));
}
