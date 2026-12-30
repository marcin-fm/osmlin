#include "StreetImageryTest.h"

#include "imagery/MapillaryTile.h"
#include "imagery/PanoramaxTile.h"
#include "imagery/StreetImageryLayer.h"
#include "imagery/StreetImageryTileFixtures.h"
#include "map/MapView.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/imagery/StreetImageryTileServer.h"
#include "plugins/BundledPlugins.h"
#include "settings/ApplicationProfiles.h"

#include <proto/vector_tile.pb.h>

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace MapViewTestSupport;

namespace
{
void overlappingTiles(QByteArray &mapillaryBytes, QGeoCoordinate &coordinate)
{
    OsmAnd::VectorTile::Tile mapillaryTile;
    QVERIFY(mapillaryTile.ParseFromString(sampleMapillaryTile().toStdString()));
    auto *point = mapillaryTile.mutable_layers(0)->mutable_features(0);
    // The Panoramax tile's center is 9/16 across this zoom-14 tile.
    point->set_geometry(1, 4608);
    point->set_geometry(2, 4608);
    mapillaryBytes = QByteArray::fromStdString(mapillaryTile.SerializeAsString());
    const auto mapillaryDecoded = Mapillary::decodeTile(mapillaryBytes, 14, 9291, 5025);
    const auto panoramaxDecoded = Panoramax::decodeTile(sampleTile(), 17, 74332, 40204);
    QVERIFY(mapillaryDecoded && mapillaryDecoded->pictures.size() == 1);
    QVERIFY(panoramaxDecoded && panoramaxDecoded->pictures.size() == 1);
    coordinate = panoramaxDecoded->pictures.first().coordinate;
    QCOMPARE(mapillaryDecoded->pictures.first().coordinate, coordinate);
}

void serveOverlappingTiles(StreetImageryTileServer &panoramaxServer, StreetImageryTileServer &mapillaryServer)
{
    panoramaxServer.selectedPath = "/api/map/2/17/74332/40204.mvt";
    QVERIFY(panoramaxServer.listen(QHostAddress::LocalHost));
    panoramaxServer.sequenceBody = R"({"features":[],"links":[]})";
    mapillaryServer.selectedPath = "/tiles/14/9291/5025/";
    QVERIFY(mapillaryServer.listen(QHostAddress::LocalHost));
}

template<typename Scenario>
void withBothProviders(Scenario scenario)
{
    QByteArray mapillaryBytes;
    QGeoCoordinate coordinate;
    overlappingTiles(mapillaryBytes, coordinate);
    if (QTest::currentTestFailed())
        return;
    StreetImageryTileServer panoramaxServer(sampleTile());
    StreetImageryTileServer mapillaryServer(mapillaryBytes, QStringLiteral("/tiles/"));
    serveOverlappingTiles(panoramaxServer, mapillaryServer);
    if (QTest::currentTestFailed())
        return;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    StreetImageryLayer panoramax(settings, &profiles, panoramaxServer.endpoint());
    panoramax.setSequenceEndpoint(panoramaxServer.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    StreetImageryLayer mapillary(StreetImageryLayer::MapillaryProvider, settings, &profiles, {},
                                mapillaryServer.endpoint());
    mapillary.setPhotoEndpoint(mapillaryServer.photoEndpoint());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.panoramax"), true));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.mapillary"), true));
    panoramax.setShowOnMap(true);
    mapillary.setShowOnMap(true);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("panoramax"), QVariant::fromValue(&panoramax)},
        {QStringLiteral("mapillary"), QVariant::fromValue(&mapillary)},
    }, MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))},
                     {coordinate.longitude(), coordinate.latitude()}, 17);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(panoramax.enabled() && mapillary.enabled());
    QTRY_COMPARE(panoramax.features().pictures.size(), 1);
    QTRY_COMPARE(mapillary.features().pictures.size(), 1);
    QVERIFY(panoramaxServer.requests.contains(panoramaxServer.selectedPath));
    QVERIFY(mapillaryServer.requests.contains(mapillaryServer.selectedPath));
    QVERIFY(panoramax.showOnMap());
    QVERIFY(mapillary.showOnMap());
    scenario(window, map, plugins, panoramax, mapillary, coordinate);
}
}

void StreetImageryTest::selectsRemainingImageryProviderWithTouch()
{
    withBothProviders([](QQuickWindow *window, MapView *map, BundledPlugins &plugins,
                         StreetImageryLayer &panoramax, StreetImageryLayer &mapillary, const QGeoCoordinate &) {
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));

        QSignalSpy selectedPanoramax(map, &MapView::panoramaxPictureSelected);
        const QSignalSpy selectedMapillary(map, &MapView::mapillaryPictureSelected);
        const QSignalSpy choices(map, &MapView::multiplePoisSelected);
        auto *placePanel = window->findChild<QObject *>(QStringLiteral("placePanel"));
        QVERIFY(placePanel);
        map->mapPointSelected(QPointF(2, 48));
        QTRY_VERIFY(placePanel->property("visible").toBool());
        map->panoramaxPictureSelected(QStringLiteral("missing"));
        QVERIFY(placePanel->property("visible").toBool());
        map->panoramaxPictureSelected(QStringLiteral("sample-image"));
        QTRY_VERIFY(!placePanel->property("visible").toBool());
        auto *dialog = window->findChild<QObject *>(QStringLiteral("panoramaxPictureDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        selectedPanoramax.clear();
        auto *touch = QTest::createTouchDevice();
        const QPoint pin = sceneCenter(map);
        QVERIFY(QRect(QPoint(), window->size()).contains(pin));
        QTest::touchEvent(window, touch).press(0, pin, window);
        QTest::touchEvent(window, touch).release(0, pin, window);
        QTRY_COMPARE(choices.size(), 1);
        const auto candidates = choices.first().first().toList();
        QCOMPARE(candidates.size(), 2);
        QSet<QString> entries;
        for (const auto &candidate : candidates) {
            const auto entry = candidate.toMap();
            entries.insert(entry.value(QStringLiteral("name")).toString()
                           + QStringLiteral(" — ") + entry.value(QStringLiteral("category")).toString());
        }
        QCOMPARE(entries, QSet<QString>({QStringLiteral("sample-image — Panoramax"),
                                        QStringLiteral("9007199254740993 — Mapillary")}));
        auto *chooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
        QVERIFY(chooser);
        QTRY_VERIFY(chooser->property("opened").toBool());
        QQuickItem *panoramaxChoice = nullptr;
        QTRY_VERIFY((panoramaxChoice = visibleItemWithText(window, QStringLiteral("sample-image — Panoramax"))));
        const QPoint choicePoint = sceneCenter(panoramaxChoice);
        QTest::touchEvent(window, touch).press(0, choicePoint, window);
        QTest::touchEvent(window, touch).release(0, choicePoint, window);
        QTRY_COMPARE(selectedPanoramax.size(), 1);
        QCOMPARE(selectedPanoramax.first().first().toString(), QStringLiteral("sample-image"));
        QCOMPARE(selectedMapillary.size(), 0);
        QTRY_VERIFY(!placePanel->property("visible").toBool());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(plugins.setEnabled(QStringLiteral("osmand.panoramax"), false));
        QTRY_VERIFY(!panoramax.enabled());
        QTRY_VERIFY(panoramax.features().pictures.isEmpty());
        QCOMPARE(mapillary.features().pictures.size(), 1);
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        QCOMPARE(sceneCenter(map), pin);
        QTest::touchEvent(window, touch).press(0, pin, window);
        QTest::touchEvent(window, touch).release(0, pin, window);
        QTRY_COMPARE(selectedMapillary.size(), 1);
        QCOMPARE(selectedMapillary.first().first().toString(), QStringLiteral("9007199254740993"));
        QCOMPARE(selectedPanoramax.size(), 1);
        auto *mapillaryDialog = window->findChild<QObject *>(QStringLiteral("mapillaryPictureDialog"));
        QVERIFY(mapillaryDialog);
        QTRY_VERIFY(mapillaryDialog->property("opened").toBool());
        const auto selected = mapillaryDialog->property("picture").toMap();
        QCOMPARE(selected.value(QStringLiteral("id")).toString(), QStringLiteral("9007199254740993"));
        map->mapillaryPictureSelected(QStringLiteral("missing"));
        QVERIFY(mapillaryDialog->property("opened").toBool());
        QCOMPARE(mapillaryDialog->property("picture").toMap(), selected);
    });
}

void StreetImageryTest::clearsBothImageryProvidersWhenMapCloses()
{
    withBothProviders([](auto *, auto *map, auto &, auto &panoramax, auto &mapillary, const auto &coordinate) {
        QVERIFY(map->mapAvailable());
        QVERIFY(!panoramax.features().pictures.isEmpty());
        QVERIFY(!mapillary.features().pictures.isEmpty());
        map->restoreMaps({}, {coordinate.longitude(), coordinate.latitude()}, 17);
        QTRY_VERIFY(!map->mapAvailable());
        QTRY_VERIFY(panoramax.features().pictures.isEmpty());
        QTRY_VERIFY(mapillary.features().pictures.isEmpty());
        QVERIFY(panoramax.enabled());
        QVERIFY(mapillary.enabled());
        QVERIFY(panoramax.showOnMap());
        QVERIFY(mapillary.showOnMap());
    });
}

void StreetImageryTest::clearsOnlyDetachedPanoramaxFeatures()
{
    withBothProviders([](auto *, auto *map, auto &, auto &panoramax, auto &mapillary, const auto &) {
        QVERIFY(map->mapAvailable());
        QCOMPARE(map->panoramax(), &panoramax);
        QCOMPARE(map->mapillary(), &mapillary);
        QVERIFY(!panoramax.features().pictures.isEmpty());
        QVERIFY(!mapillary.features().pictures.isEmpty());

        QSignalSpy panoramaxChanged(map, &MapView::panoramaxChanged);
        map->setPanoramax(nullptr);

        QVERIFY(map->panoramax() == nullptr);
        QCOMPARE(panoramaxChanged.size(), 1);
        QTRY_VERIFY(panoramax.features().pictures.isEmpty());
        QCOMPARE(map->mapillary(), &mapillary);
        QCOMPARE(mapillary.features().pictures.size(), 1);
        QVERIFY(panoramax.enabled());
        QVERIFY(mapillary.enabled());
        QVERIFY(panoramax.showOnMap());
        QVERIFY(mapillary.showOnMap());

        map->setPanoramax(nullptr);
        QVERIFY(map->panoramax() == nullptr);
        QCOMPARE(panoramaxChanged.size(), 1);
    });
}
