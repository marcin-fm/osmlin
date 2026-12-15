#include "mapview/imagery/StreetImageryTest.h"
#include "imagery/StreetImageryTileFixtures.h"

#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "imagery/MapillaryTile.h"
#include "map/MapView.h"
#include "imagery/PanoramaxTile.h"
#include "imagery/StreetImageryLayer.h"
#include "mapview/CheckedTouch.h"
#include "mapview/imagery/StreetImageryTileServer.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <proto/vector_tile.pb.h>

#include <QQmlApplicationEngine>
#include <QBuffer>
#include <QImage>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include <algorithm>
#include <ctime>
#include <limits>

using namespace MapViewTestSupport;

void StreetImageryTest::selectsRemainingImageryProviderWithTouch()
{
    OsmAnd::VectorTile::Tile mapillaryTile;
    QVERIFY(mapillaryTile.ParseFromString(sampleMapillaryTile().toStdString()));
    auto *point = mapillaryTile.mutable_layers(0)->mutable_features(0);
    // The Panoramax tile's center is 9/16 across this zoom-14 tile.
    point->set_geometry(1, 4608);
    point->set_geometry(2, 4608);
    const QByteArray mapillaryBytes = QByteArray::fromStdString(mapillaryTile.SerializeAsString());
    const auto mapillaryDecoded = Mapillary::decodeTile(mapillaryBytes, 14, 9291, 5025);
    const auto panoramaxDecoded = Panoramax::decodeTile(sampleTile(), 17, 74332, 40204);
    QVERIFY(mapillaryDecoded && mapillaryDecoded->pictures.size() == 1);
    QVERIFY(panoramaxDecoded && panoramaxDecoded->pictures.size() == 1);
    const auto coordinate = panoramaxDecoded->pictures.first().coordinate;
    QCOMPARE(mapillaryDecoded->pictures.first().coordinate, coordinate);

    StreetImageryTileServer panoramaxServer(sampleTile());
    panoramaxServer.selectedPath = "/api/map/2/17/74332/40204.mvt";
    QVERIFY(panoramaxServer.listen(QHostAddress::LocalHost));
    panoramaxServer.sequenceBody = R"({"features":[],"links":[]})";
    StreetImageryTileServer mapillaryServer(mapillaryBytes, QStringLiteral("/tiles/"));
    mapillaryServer.selectedPath = "/tiles/14/9291/5025/";
    QVERIFY(mapillaryServer.listen(QHostAddress::LocalHost));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    StreetImageryLayer panoramax(settings, &profiles, panoramaxServer.endpoint());
    panoramax.setSequenceEndpoint(panoramaxServer.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    StreetImageryLayer mapillary(StreetImageryLayer::MapillaryProvider, settings, &profiles, {},
                                mapillaryServer.endpoint());
    mapillary.setPhotoEndpoint(mapillaryServer.endpoint().resolved(QUrl(QStringLiteral("photo"))));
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
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    window->update();
    QTRY_VERIFY(!frame.isEmpty());

    const QSignalSpy selectedPanoramax(map, &MapView::panoramaxPictureSelected);
    const QSignalSpy selectedMapillary(map, &MapView::mapillaryPictureSelected);
    auto *touch = QTest::createTouchDevice();
    const QPoint pin = sceneCenter(map);
    QVERIFY(QRect(QPoint(), window->size()).contains(pin));
    QTest::touchEvent(window, touch).press(0, pin, window);
    QTest::touchEvent(window, touch).release(0, pin, window);
    QTRY_COMPARE(selectedPanoramax.size(), 1);
    QCOMPARE(selectedPanoramax.first().first().toString(), QStringLiteral("sample-image"));
    QCOMPARE(selectedMapillary.size(), 0);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("panoramaxPictureDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.panoramax"), false));
    QTRY_VERIFY(!panoramax.enabled());
    QTRY_VERIFY(panoramax.features().pictures.isEmpty());
    QCOMPARE(mapillary.features().pictures.size(), 1);
    frame.clear();
    window->update();
    QTRY_VERIFY(!frame.isEmpty());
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
}

void StreetImageryTest::navigatesLoadedImagerySequence()
{
    {
        StreetImageryTileServer standaloneServer(sampleMapillaryTile(true, ""), QStringLiteral("/tiles/"));
        QVERIFY(standaloneServer.listen(QHostAddress::LocalHost));
        QTemporaryDir standaloneDirectory;
        QSettings standaloneSettings(standaloneDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        StreetImageryLayer standalone(StreetImageryLayer::MapillaryProvider, standaloneSettings, nullptr, {},
                                      standaloneServer.endpoint());
        standalone.setSequenceEndpoint(standaloneServer.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
        standalone.setEnabled(true);
        standalone.setShowOnMap(true);
        standalone.setViewport(QGeoRectangle(QGeoCoordinate(0.01, 0.01), 0.001, 0.001), 17);
        QTRY_COMPARE(standalone.features().pictures.size(), 2);
        const QString id = QStringLiteral("9007199254740993");
        QVERIFY(!standalone.pictureDetails(id).isEmpty());
        QVERIFY(standalone.sequenceNeighbor(id, 1).isEmpty());
        QVERIFY(standalone.sequenceStatus(id).contains(QStringLiteral("unavailable")));
        const auto requests = standaloneServer.requests.size();
        standalone.loadSequence(id);
        standalone.retrySequence(id);
        QCOMPARE(standaloneServer.requests.size(), requests);
    }
    StreetImageryTileServer server(sampleMapillaryTile(true, "river+&=test"), QStringLiteral("/tiles/"));
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    StreetImageryLayer layer(StreetImageryLayer::MapillaryProvider, settings, nullptr, {}, server.endpoint());
    layer.setEnabled(true);
    layer.setShowOnMap(true);
    layer.setViewport(QGeoRectangle(QGeoCoordinate(0.01, 0.01), 0.001, 0.001), 17);
    QTRY_COMPARE(layer.features().pictures.size(), 2);
    const QString first = QStringLiteral("9007199254740993");
    QCOMPARE(layer.sequenceNeighbor(first, 1).value(QStringLiteral("id")).toString(), QStringLiteral("42"));
    QCOMPARE(layer.sequenceNeighbor(QStringLiteral("42"), -1).value(QStringLiteral("id")).toString(), first);
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("limited")));
    QVERIFY(layer.cacheBytes() > 0);
    QVERIFY(layer.cacheBytes() <= layer.cacheLimit());
    QVERIFY(layer.sequenceNeighbor(first, -1).isEmpty());
    QVERIFY(layer.sequenceNeighbor(first, 0).isEmpty());
    QVERIFY(layer.sequenceNeighbor(QStringLiteral("missing"), 1).isEmpty());
    QVERIFY(layer.setFilters({}, QDate(2024, 7, 18), false));
    QVERIFY(layer.sequenceNeighbor(first, 1).isEmpty());
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("No other")));
    QVERIFY(layer.sequenceStatus(QStringLiteral("missing")).contains(QStringLiteral("no longer")));
    layer.retry();
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(server.requests.size(), 1);
    layer.setEnabled(false);
    layer.clearCache();
    QCOMPARE(layer.cacheBytes(), 0);
    QCOMPARE(server.requests.size(), 1);
    layer.setEnabled(true);
    layer.setViewport(QGeoRectangle(QGeoCoordinate(20, -20), 30, 30), 17);
    QTRY_VERIFY(layer.error().contains(QStringLiteral("too large")));
    QCOMPARE(server.requests.size(), 1);
    QVERIFY(layer.features().pictures.isEmpty());
    layer.setViewport(QGeoRectangle(QGeoCoordinate(0.01, 0.01), 0.001, 0.001), 17);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.error().isEmpty());
    QCOMPARE(server.requests.size(), 2);

    layer.setSequenceEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    server.sequenceBody = R"({"data":[],"paging":{"next":"?after=next-page"}})";
    server.sequenceBodies.insert("/api/images?after=next-page", R"({"data":[
      {"id":"offscreen","sequence":"river+&=test","captured_at":1721320000000,
       "geometry":{"coordinates":[3,48]}}
    ]})");
    QVERIFY(layer.setFilters({}, {}, false));
    layer.loadSequence(first);
    QTRY_VERIFY(std::any_of(server.requests.cbegin(), server.requests.cend(), [](const auto &request) {
        return request.contains("sequence_ids=river%2B%26%3Dtest");
    }));
    QTRY_COMPARE(layer.sequenceNeighbor(first, 1).value(QStringLiteral("id")).toString(),
                 QStringLiteral("offscreen"));
    QVERIFY(server.requests.contains("/api/images?after=next-page"));
    QVERIFY(layer.sequenceStatus(QStringLiteral("missing")).contains(QStringLiteral("no longer")));
    server.sequenceBody = R"({"data":[
      {"id":"overflow","sequence":"river+&=test","captured_at":1e100,"geometry":{"coordinates":[3,48]}},
      {"id":"underflow","sequence":"river+&=test","captured_at":-1e100,"geometry":{"coordinates":[3,48]}},
      {"id":"fraction","sequence":"river+&=test","captured_at":1721320000000.75,"geometry":{"coordinates":[3,48]}},
      {"id":"fraction-after","sequence":"river+&=test","captured_at":1721320000001.25,"geometry":{"coordinates":[3,48]}},
      {"id":"negative-fraction","sequence":"river+&=test","captured_at":-1.75,"geometry":{"coordinates":[3,48]}},
      {"id":"bad-time","sequence":"river+&=test","captured_at":true,"geometry":{"coordinates":[3,48]}},
      {"id":"valid-time","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[3,48]}},
      {"id":"pic+&id=other","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[3,48]}}
    ]})";
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("valid-time")).isEmpty());
    QVERIFY(layer.pictureDetails(QStringLiteral("overflow")).isEmpty());
    QVERIFY(layer.pictureDetails(QStringLiteral("underflow")).isEmpty());
    QVERIFY(layer.pictureDetails(QStringLiteral("bad-time")).isEmpty());
    QCOMPARE(layer.pictureDetails(QStringLiteral("fraction")).value(QStringLiteral("capturedAt")).toDateTime().toMSecsSinceEpoch(),
             1721320000000LL);
    QCOMPARE(layer.pictureDetails(QStringLiteral("negative-fraction")).value(QStringLiteral("capturedAt")).toDateTime().toMSecsSinceEpoch(),
             -1LL);
    QCOMPARE(layer.sequenceNeighbor(QStringLiteral("fraction"), 1).value(QStringLiteral("id")).toString(),
             QStringLiteral("pic+&id=other"));
    QCOMPARE(layer.sequenceNeighbor(QStringLiteral("valid-time"), 1).value(QStringLiteral("id")).toString(),
             QStringLiteral("fraction-after"));
    const QUrl reservedViewer = layer.pictureDetails(QStringLiteral("pic+&id=other")).value(QStringLiteral("url")).toUrl();
    QVERIFY(reservedViewer.toEncoded().contains("photo_id=pic%2B%26id%3Dother"));
    QCOMPARE(QUrlQuery(reservedViewer).queryItemValue(QStringLiteral("photo_id"), QUrl::FullyDecoded),
             QStringLiteral("pic+&id=other"));
    server.sequenceBody = R"({"data":[],"paging":{"next":"?after=next-page"}})";
    const auto requestCount = server.requests.size();
    layer.retrySequence(first);
    QTRY_VERIFY(server.requests.size() > requestCount);
    QTRY_COMPARE(layer.sequenceNeighbor(first, 1).value(QStringLiteral("id")).toString(),
                 QStringLiteral("offscreen"));

    layer.clearCache();
    QTRY_COMPARE(layer.features().pictures.size(), 2);
    server.sequenceBody = R"({"data":[],"paging":{"next":"https://elsewhere.invalid/api/images?after=next"}})";
    layer.loadSequence(first);
    QTRY_VERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QVERIFY(layer.sequenceStatus(QStringLiteral("missing")).contains(QStringLiteral("no longer")));
    QVERIFY(layer.sequenceNeighbor(first, 1).value(QStringLiteral("id")).toString() != QStringLiteral("offscreen"));
    server.holdSequence = true;
    layer.retrySequence(first);
    QTRY_VERIFY(server.heldSequence);
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("Loading")));
    layer.retrySequence(QStringLiteral("missing"));
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("limited"))
            || layer.sequenceStatus(first).contains(QStringLiteral("No other")));
    QTRY_VERIFY(!server.heldSequence);
    QVERIFY(layer.sequenceStatus(QStringLiteral("missing")).contains(QStringLiteral("no longer")));
    server.holdSequence = false;
    server.sequenceBody = R"({"data":[]})";
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.sequenceStatus(first).contains(QStringLiteral("Loading")));
    server.holdSequence = true;
    layer.retrySequence(first);
    QTRY_VERIFY(server.heldSequence);
    QPointer<QTcpSocket> oldRequest = server.heldSequence;
    server.heldSequence.clear();
    layer.retrySequence(first);
    QTRY_VERIFY(!oldRequest);
    QTRY_VERIFY(server.heldSequence);
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("Loading")));
    server.holdSequence = false;
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.sequenceStatus(first).contains(QStringLiteral("Loading")));
    const auto beforeCycle = server.requests.size();
    server.sequenceBody = R"({"data":[],"paging":{"next":"?after=cycle-a"}})";
    server.sequenceBodies.insert("/api/images?after=cycle-a", R"({"data":[],"paging":{"next":"?after=cycle-b"}})");
    server.sequenceBodies.insert("/api/images?after=cycle-b", R"({"data":[],"paging":{"next":"?after=cycle-a"}})");
    layer.retrySequence(first);
    QTRY_VERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QCOMPARE(server.requests.size() - beforeCycle, 3);
    server.sequenceBody = R"({"data":[
      {"id":"fragment-partial","sequence":"river+&=test","captured_at":1721320000000,
       "geometry":{"coordinates":[3,48]}}],"paging":{"next":"?after=fragment#first"}})";
    server.sequenceBodies.insert("/api/images?after=fragment",
                                 R"({"data":[],"paging":{"next":"?after=fragment#second"}})");
    const auto beforeFragment = server.requests.size();
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("fragment-partial")).isEmpty());
    QTRY_VERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QCOMPARE(server.requests.size() - beforeFragment, 2);
    server.sequenceBody = R"({"data":[
      {"id":"duplicate","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[3,48]}}
    ],"paging":{"next":"?after=overlap"}})";
    server.sequenceBodies.insert("/api/images?after=overlap", R"({"data":[
      {"id":"duplicate","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[4,49]}},
      {"id":"unique","sequence":"river+&=test","captured_at":1721321000000,"geometry":{"coordinates":[5,50]}}
    ]})");
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("unique")).isEmpty());
    QCOMPARE(layer.pictureDetails(QStringLiteral("duplicate")).value(QStringLiteral("coordinate")).value<QGeoCoordinate>(),
             QGeoCoordinate(48, 3));
    QCOMPARE(layer.sequenceNeighbor(QStringLiteral("duplicate"), 1).value(QStringLiteral("id")).toString(),
             QStringLiteral("unique"));
    server.sequenceBody = R"({"data":[
      {"id":"partial","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[3,48]}}
    ],"paging":{"next":42}})";
    layer.retrySequence(first);
    QTRY_VERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QVERIFY(!layer.pictureDetails(QStringLiteral("partial")).isEmpty());
    server.sequenceBody = R"({"data":[
      {"id":"recovered","sequence":"river+&=test","captured_at":1721320000000,"geometry":{"coordinates":[3,48]}}
    ]})";
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("recovered")).isEmpty());
    QVERIFY(!layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QVERIFY(layer.pictureDetails(QStringLiteral("partial")).isEmpty());
    server.sequenceBody = R"({"data":[
      {"id":"bad-link-partial","sequence":"river+&=test","captured_at":1721320000000,
       "geometry":{"coordinates":[3,48]}}],"paging":{"next":"?after=%ZZ"}})";
    const auto requestsBeforeBadLink = server.requests.size();
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("bad-link-partial")).isEmpty());
    QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QCOMPARE(server.requests.size() - requestsBeforeBadLink, 1);
    server.sequenceBody = R"({"data":[
      {"id":"bad-link-recovered","sequence":"river+&=test","captured_at":1721320000000,
       "geometry":{"coordinates":[3,48]}}]})";
    layer.retrySequence(first);
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("bad-link-recovered")).isEmpty());
    QVERIFY(!layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QVERIFY(layer.pictureDetails(QStringLiteral("bad-link-partial")).isEmpty());
    for (const auto &paging : {QByteArrayLiteral("\"paging\":42"),
                               QByteArrayLiteral("\"paging\":{\"next\":false}")}) {
        server.sequenceBody = QByteArrayLiteral(R"({"data":[
          {"id":"partial-again","sequence":"river+&=test","captured_at":1721320000000,
           "geometry":{"coordinates":[3,48]}}],)") + paging + '}';
        layer.retrySequence(first);
        QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("partial-again")).isEmpty());
        QVERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    }
    for (const auto &paging : {QByteArrayLiteral("\"paging\":null"),
                               QByteArrayLiteral("\"paging\":{\"next\":null}")}) {
        server.sequenceBody = QByteArrayLiteral(R"({"data":[
          {"id":"recovered-again","sequence":"river+&=test","captured_at":1721320000000,
           "geometry":{"coordinates":[3,48]}}],)") + paging + '}';
        layer.retrySequence(first);
        QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("recovered-again")).isEmpty());
        QVERIFY(!layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
        QVERIFY(layer.pictureDetails(QStringLiteral("partial-again")).isEmpty());
    }
    QJsonArray many;
    for (int i = 0; i < 10001; ++i)
        many.append(QJsonObject{{QStringLiteral("id"), QString::number(i)},
            {QStringLiteral("sequence"), QStringLiteral("river+&=test")},
            {QStringLiteral("captured_at"), 1721320000000.0},
            {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("coordinates"), QJsonArray{3, 48}}}}});
    many.prepend(many.first());
    server.sequenceBody = QJsonDocument(QJsonObject{{QStringLiteral("data"), many}}).toJson(QJsonDocument::Compact);
    layer.retrySequence(first);
    QTRY_VERIFY(layer.sequenceStatus(first).contains(QStringLiteral("could not be loaded completely")));
    QVERIFY(!layer.pictureDetails(QStringLiteral("9999")).isEmpty());
    QVERIFY(layer.pictureDetails(QStringLiteral("10000")).isEmpty());
}

void StreetImageryTest::retriesFailedImageryTile()
{
    StreetImageryTileServer server(sampleMapillaryTile(), QStringLiteral("/tiles/"));
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.malformed = true;
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    StreetImageryLayer layer(StreetImageryLayer::MapillaryProvider, settings, nullptr, QStringLiteral("test+&=token"), server.endpoint());
    layer.setEnabled(true);
    layer.setShowOnMap(true);
    layer.setViewport(QGeoRectangle(QGeoCoordinate(0.01, 0.01), 0.001, 0.001), 17);
    QTRY_VERIFY(!layer.error().isEmpty());
    QVERIFY(layer.features().pictures.isEmpty());
    server.malformed = false;
    layer.retry();
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.error().isEmpty());
    QCOMPARE(server.requests.size(), 2);
    for (const auto &request : server.requests) {
        const QUrlQuery query(QUrl::fromEncoded(request));
        QCOMPARE(query.queryItems(QUrl::FullyDecoded).size(), 1);
        QCOMPARE(query.queryItemValue(QStringLiteral("access_token"), QUrl::FullyDecoded), QStringLiteral("test+&=token"));
        QVERIFY(request.contains("access_token=test%2B%26%3Dtoken"));
    }
}

void StreetImageryTest::reloadsMapillaryCreatorAttribution()
{
    OsmAnd::VectorTile::Tile creators;
    QVERIFY(creators.ParseFromString(sampleMapillaryTile().toStdString()));
    auto *creatorImages = creators.mutable_layers(0);
    auto *creatorSequences = creators.mutable_layers(1);
    for (auto *layer : {creatorImages, creatorSequences}) {
        auto *feature = layer->mutable_features(0);
        feature->add_tags(layer->keys_size());
        feature->add_tags(layer->values_size());
        layer->add_keys("organization_id");
        layer->add_values()->set_uint_value(777);
        feature->add_tags(layer->keys_size());
        feature->add_tags(layer->values_size());
        layer->add_keys("creator_id");
        if (layer == creatorImages)
            layer->add_values()->set_uint_value(9007199254740993ULL);
        else
            layer->add_values()->set_string_value("42");
    }
    StreetImageryTileServer creatorServer(QByteArray::fromStdString(creators.SerializeAsString()),
                                          QStringLiteral("/tiles/"));
    QVERIFY(creatorServer.listen(QHostAddress::LocalHost));
    QTemporaryDir creatorDirectory;
    QVERIFY(creatorDirectory.isValid());
    QSettings creatorSettings(creatorDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    StreetImageryLayer creatorLayer(StreetImageryLayer::MapillaryProvider, creatorSettings, nullptr,
                                    QStringLiteral("fixture-token"), creatorServer.endpoint());
    creatorLayer.setEnabled(true);
    creatorLayer.setShowOnMap(true);
    creatorLayer.setViewport(QGeoRectangle(QGeoCoordinate(0.01, 0.01), 0.001, 0.001), 17);
    QTRY_COMPARE(creatorLayer.features().pictures.size(), 1);
    QCOMPARE(creatorLayer.features().pictures.first().accountId, QStringLiteral("9007199254740993"));
    QCOMPARE(creatorLayer.features().sequences.size(), 1);
    QCOMPARE(creatorLayer.features().sequences.first().accountId, QStringLiteral("42"));
    const auto requestsBeforeClear = creatorServer.requests.size();
    creatorLayer.clearCache();
    QTRY_VERIFY(creatorServer.requests.size() > requestsBeforeClear);
    QTRY_VERIFY(!creatorLayer.loading());
    QCOMPARE(creatorLayer.features().pictures.size(), 1);
    QCOMPARE(creatorLayer.features().pictures.first().accountId, QStringLiteral("9007199254740993"));
    QCOMPARE(creatorLayer.features().sequences.size(), 1);
    QCOMPARE(creatorLayer.features().sequences.first().accountId, QStringLiteral("42"));

}

void StreetImageryTest::loadsMapillaryWithFilters()
{
    OsmAnd::VectorTile::Tile source;
    QVERIFY(source.ParseFromString(sampleMapillaryTile().toStdString()));
    auto *sequences = source.mutable_layers(1);
    auto *line = sequences->mutable_features(0);
    sequences->add_keys("captured_at");
    sequences->add_keys("is_pano");
    sequences->add_values()->set_uint_value(1721289600000ULL);
    sequences->add_values()->set_bool_value(true);
    sequences->add_values()->set_bool_value(false);
    sequences->add_values()->set_uint_value(1721462400000ULL);
    line->add_tags(0);
    line->add_tags(0);
    line->add_tags(1);
    line->add_tags(1);
    auto *flat = sequences->add_features();
    flat->CopyFrom(*line);
    flat->set_tags(3, 2);
    auto *later = sequences->add_features();
    later->CopyFrom(*line);
    later->set_tags(1, 3);
    auto *missing = sequences->add_features();
    missing->CopyFrom(*line);
    missing->clear_tags();
    StreetImageryTileServer server(QByteArray::fromStdString(source.SerializeAsString()), QStringLiteral("/tiles/"));
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    StreetImageryLayer unavailable(StreetImageryLayer::MapillaryProvider, settings, &profiles, {});
    QVERIFY(!unavailable.available());
    StreetImageryLayer layer(StreetImageryLayer::MapillaryProvider, settings, &profiles,
                             QStringLiteral("fixture-token"), server.endpoint());
    layer.setPhotoEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("photo"))));
    const QUrl photoUrl = layer.photoUrl(QStringLiteral("42&photo_id=other"));
    QCOMPARE(photoUrl.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(QUrlQuery(photoUrl).queryItemValue(QStringLiteral("photo_id")),
             QStringLiteral("42&photo_id=other"));
    const QUrl reservedPhoto = layer.photoUrl(QStringLiteral("42+&photo_id=other"));
    QVERIFY(reservedPhoto.toEncoded().contains("photo_id=42%2B%26photo_id%3Dother"));
    QCOMPARE(QUrlQuery(reservedPhoto).queryItems(QUrl::FullyDecoded).size(), 2);
    QCOMPARE(QUrlQuery(reservedPhoto).queryItemValue(QStringLiteral("photo_id"), QUrl::FullyDecoded),
             QStringLiteral("42+&photo_id=other"));
    QVERIFY(layer.photoUrl({}).isEmpty());
    QVERIFY(layer.available());
    layer.setEnabled(true);
    layer.setShowOnMap(true);
    const QGeoCoordinate center(0.01, 0.01);
    const QGeoRectangle bounds(center, 0.001, 0.001);
    layer.setViewport(bounds, 16);
    QTRY_COMPARE(server.requests.size(), 1);
    QCOMPARE(server.requests.first(), QByteArray("/tiles/13/4096/4095/?access_token=fixture-token"));
    QTRY_VERIFY(!layer.loading());
    QCOMPARE(layer.features().pictures.size(), 0);
    QCOMPARE(layer.features().sequences.size(), 4);
    const auto captureDate = QDateTime::fromMSecsSinceEpoch(1721289600000LL, QTimeZone::utc()).toLocalTime().date();
    QVERIFY(layer.setFilters(captureDate, captureDate, false));
    QCOMPARE(layer.features().sequences.size(), 2);
    QVERIFY(layer.setFilters(captureDate, captureDate, true));
    QCOMPARE(layer.features().sequences.size(), 1);
    QVERIFY(layer.setFilters({}, {}, true));
    QCOMPARE(layer.features().sequences.size(), 2);
    QVERIFY(layer.setFilters(captureDate.addDays(10), {}, false));
    QVERIFY(layer.features().sequences.isEmpty());
    QVERIFY(layer.setFilters({}, {}, false));
    QCOMPARE(layer.features().sequences.size(), 4);

    layer.setViewport(bounds, 17);
    QTRY_COMPARE(server.requests.size(), 2);
    QCOMPARE(server.requests.last(), QByteArray("/tiles/14/8192/8191/?access_token=fixture-token"));
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    {
        const auto previousTimezone = qgetenv("TZ");
        const auto restoreTimezone = qScopeGuard([&] {
            if (previousTimezone.isNull())
                qunsetenv("TZ");
            else
                qputenv("TZ", previousTimezone);
            tzset();
        });
        qputenv("TZ", "Pacific/Honolulu");
        tzset();
        const auto captureDate = layer.features().pictures.first().capturedAt.toLocalTime().date();
        QCOMPARE(captureDate, QDate(2024, 7, 17));
        QVERIFY(layer.setFilters(captureDate, captureDate, false));
        QCOMPARE(layer.features().pictures.size(), 1);
        QVERIFY(layer.setFilters(captureDate.addDays(1), captureDate.addDays(1), false));
        QVERIFY(layer.features().pictures.isEmpty());
        Mapillary::Filters dateFilter{{}, captureDate, false};
        StreetImagery::Picture undated;
        QVERIFY(!dateFilter.accepts(undated));
        dateFilter.through = {};
        QVERIFY(dateFilter.accepts(undated));
    }
    QVERIFY(!layer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 17), false));
    QVERIFY(layer.setFilters({}, QDate(2024, 7, 17), false));
    QVERIFY(layer.features().pictures.isEmpty());
    QVERIFY(layer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), true));
    QCOMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(server.requests.size(), 2);
    layer.clearCache();
    QTRY_COMPARE(server.requests.size(), 3);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    StreetImageryLayer restored(StreetImageryLayer::MapillaryProvider, settings, &profiles, {});
    QCOMPARE(restored.from(), QDate(2024, 7, 18));
    QCOMPARE(restored.through(), QDate(2024, 7, 18));
    QVERIFY(restored.panoramaOnly());
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(!layer.showOnMap());
    QCOMPARE(layer.from(), QDate(2024, 7, 18));
    layer.setShowOnMap(true);
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(layer.showOnMap());
    layer.setShowOnMap(false);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(layer.showOnMap());
    QVERIFY(layer.panoramaOnly());
}

void StreetImageryTest::persistsMapillaryProviderAcrossPluginRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const QString pluginId = QStringLiteral("osmand.mapillary");

    {
        BundledPlugins plugins(settings, &profiles);
        QVERIFY(!plugins.activeIds().contains(pluginId));
        QVERIFY(plugins.setEnabled(pluginId, true));

        StreetImageryLayer layer(StreetImageryLayer::MapillaryProvider, settings, &profiles, {});
        layer.setShowOnMap(true);
        QVERIFY(layer.showOnMap());
    }

    {
        BundledPlugins restored(settings, &profiles);
        QVERIFY(restored.activeIds().contains(pluginId));
        QVERIFY(restored.setEnabled(pluginId, false));
    }

    {
        BundledPlugins restored(settings, &profiles);
        QVERIFY(!restored.activeIds().contains(pluginId));
        QVERIFY(restored.setEnabled(pluginId, true));
    }

    BundledPlugins reenabled(settings, &profiles);
    QVERIFY(reenabled.activeIds().contains(pluginId));
    StreetImageryLayer restoredLayer(StreetImageryLayer::MapillaryProvider, settings, &profiles, {});
    QVERIFY(restoredLayer.showOnMap());
}

void StreetImageryTest::opensMapillaryPictureWithTouch()
{
    const QByteArray tile = sampleMapillaryTile();
    StreetImageryTileServer server(tile, QStringLiteral("/tiles/"));
    QImage fixture(2, 2, QImage::Format_RGB32);
    fixture.fill(Qt::blue);
    QByteArray photoBody;
    QBuffer photoBuffer(&photoBody);
    QVERIFY(photoBuffer.open(QIODevice::WriteOnly));
    QVERIFY(fixture.save(&photoBuffer, "PNG"));
    photoBuffer.close();
    server.selectedPath = "/tiles/14/9291/5025/";
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto decoded = Mapillary::decodeTile(tile, 14, 9291, 5025);
    QVERIFY(decoded && decoded->pictures.size() == 1);
    const auto coordinate = decoded->pictures.first().coordinate;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    StreetImageryLayer layer(StreetImageryLayer::MapillaryProvider, settings, &profiles, {}, server.endpoint());
    layer.setPhotoEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("photo"))));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("mapillary"), QVariant::fromValue(&layer)},
    }, MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))},
                     {coordinate.longitude(), coordinate.latitude()}, 17);
    QTRY_VERIFY(map->mapAvailable());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.mapillary"), true));
    QTRY_VERIFY(layer.enabled());
    QVERIFY(server.requests.isEmpty());

    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size() && !entries.at(index).toMap().value(QStringLiteral("mapillary")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
    window->grabWindow();
    QTRY_VERIFY(item("mapillarySettings"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        return CheckedTouch::tapControl(window, touch, control);
    };
    QVERIFY(tap(item("mapillarySettings")));
    QTRY_VERIFY(item("showMapillary") && item("showMapillary")->isVisible());
    QVERIFY(tap(item("showMapillary")));
    QTRY_VERIFY(layer.showOnMap());
    QTRY_VERIFY(item("mapillaryPanoramasOnly") && item("applyMapillaryFilters"));
    QVERIFY(tap(item("mapillaryPanoramasOnly")));
    QQuickItem *from = nullptr;
    QQuickItem *through = nullptr;
    QVERIFY(QTest::qWaitFor([&] {
        from = item("mapillaryFrom");
        through = item("mapillaryThrough");
        return from && from->isVisible() && from->isEnabled()
            && through && through->isVisible() && through->isEnabled();
    }));
    from->setProperty("text", QStringLiteral("2024-07-19"));
    through->setProperty("text", QStringLiteral("2024-07-18"));
    QVERIFY(tap(item("applyMapillaryFilters")));
    QTRY_VERIFY(item("mapillaryFilterError") && item("mapillaryFilterError")->isVisible());
    QVERIFY(!layer.panoramaOnly());
    from->setProperty("text", QStringLiteral("0099-12-15"));
    QVERIFY(tap(item("pickMapillaryFrom")));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 99);
    QTRY_VERIFY(item("imageryMonthHeading") && item("imageryMonthHeading")->isVisible());
    QVERIFY(item("imageryMonthHeading")->property("text").toString().contains(QStringLiteral("0099")));
    QVERIFY(tap(item("imageryNextMonth")));
    QTRY_COMPARE(item("imageryMonthGrid")->property("year").toInt(), 100);
    QCOMPARE(item("imageryMonthGrid")->property("month").toInt(), 0);
    QVERIFY(tap(item("imageryPreviousMonth")));
    QTRY_COMPARE(item("imageryMonthGrid")->property("year").toInt(), 99);
    QCOMPARE(item("imageryMonthGrid")->property("month").toInt(), 11);
    QVERIFY(tap(item("imageryDateCancel")));
    QCOMPARE(from->property("text").toString(), QStringLiteral("0099-12-15"));
    from->setProperty("text", QStringLiteral("0001-01-15"));
    QVERIFY(tap(item("pickMapillaryFrom")));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 1);
    QTRY_VERIFY(item("imageryPreviousMonth") && item("imageryPreviousMonth")->isVisible());
    QVERIFY(!item("imageryPreviousMonth")->isEnabled());
    QVERIFY(tap(item("imageryNextMonth")));
    QTRY_COMPARE(item("imageryMonthGrid")->property("month").toInt(), 1);
    QVERIFY(item("imageryPreviousMonth")->isEnabled());
    QVERIFY(tap(item("imageryDateCancel")));
    QCOMPARE(from->property("text").toString(), QStringLiteral("0001-01-15"));
    from->setProperty("text", QStringLiteral("9999-12-15"));
    QVERIFY(tap(item("pickMapillaryFrom")));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 9999);
    QTRY_VERIFY(item("imageryNextMonth") && item("imageryNextMonth")->isVisible());
    QVERIFY(!item("imageryNextMonth")->isEnabled());
    QTRY_VERIFY(item("imagerySelectedDate") && item("imagerySelectedDate")->isVisible());
    const QString selectedBoundary = item("imagerySelectedDate")->property("text").toString();
    saveScreenshot(window, QStringLiteral("phone-mapillary-picker-upper-boundary.png"));
    auto *grid = item("imageryMonthGrid");
    QVERIFY(grid);
    QList<QQuickItem *> pending{grid};
    QQuickItem *invalidCell = nullptr;
    while (!pending.isEmpty()) {
        auto *candidate = pending.takeLast();
        pending.append(candidate->childItems());
        if (candidate->property("calendarIndex").isValid() && !candidate->isEnabled()
            && candidate->isVisible()) {
            invalidCell = candidate;
            break;
        }
    }
    QVERIFY2(invalidCell, "No disabled visible out-of-range calendar cell at upper boundary");
    QVERIFY(tap(invalidCell));
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), selectedBoundary);
    QVERIFY(QMetaObject::invokeMethod(grid, "clicked",
                                     Q_ARG(QDateTime, QDateTime(QDate(10000, 1, 1), QTime(12, 0), Qt::UTC))));
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), selectedBoundary);
    QVERIFY(tap(item("imageryPreviousMonth")));
    QTRY_COMPARE(item("imageryMonthGrid")->property("month").toInt(), 10);
    QTRY_VERIFY(item("imageryNextMonth") && item("imageryNextMonth")->isVisible());
    QVERIFY(item("imageryNextMonth")->isEnabled());
    QVERIFY(tap(item("imageryDateCancel")));
    QCOMPARE(from->property("text").toString(), QStringLiteral("9999-12-15"));
    from->setProperty("text", QStringLiteral("2024-07-18"));
    QVERIFY(tap(item("pickMapillaryFrom")));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-18"));
    QTRY_VERIFY(item("imageryDay-2024-07-17"));
    QVERIFY(tap(item("imageryDay-2024-07-17")));
    QTRY_COMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-17"));
    saveScreenshot(window, QStringLiteral("phone-mapillary-date-picker.png"));
    auto *keyboardDay = item("imageryDay-2024-07-16");
    QVERIFY(keyboardDay && keyboardDay->activeFocusOnTab());
    keyboardDay->forceActiveFocus();
    QTRY_VERIFY(keyboardDay->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-16"));
    QVERIFY(tap(item("imageryDateAccept")));
    QVERIFY(tap(item("pickMapillaryThrough")));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QVERIFY(tap(item("imageryDateAccept")));
    QVERIFY(tap(item("applyMapillaryFilters")));
    QTRY_VERIFY(layer.panoramaOnly());
    QCOMPARE(layer.from(), QDate(2024, 7, 16));
    QCOMPARE(layer.through(), QDate(2024, 7, 18));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    window->grabWindow();
    const QSignalSpy selected(map, &MapView::mapillaryPictureSelected);
    QVERIFY(tap(map));
    QTRY_COMPARE(selected.size(), 1);
    const QString id = selected.first().first().toString();
    QCOMPARE(id, QStringLiteral("9007199254740993"));
    const QUrl url = layer.pictureDetails(id).value(QStringLiteral("url")).toUrl();
    QCOMPARE(url.host(), QStringLiteral("osmand.net"));
    QCOMPARE(QUrlQuery(url).queryItemValue(QStringLiteral("photo_id")), id);
    QTRY_VERIFY(item("openMapillaryPicture") && item("openMapillaryPicture")->isEnabled());
    QTRY_VERIFY(item("imageryPhoto"));
    QTRY_COMPARE(item("imageryPhoto")->property("status").toInt(), 3);
    QTRY_VERIFY(item("retryImageryPhoto") && item("retryImageryPhoto")->isVisible());
    server.photoBody = photoBody;
    QVERIFY(tap(item("retryImageryPhoto")));
    QTRY_COMPARE(item("imageryPhoto")->property("status").toInt(), 1);
    QVERIFY(std::any_of(server.requests.cbegin(), server.requests.cend(), [](const auto &request) {
        return request.startsWith("/tiles/photo?") && request.contains("photo_id=9007199254740993");
    }));
    saveScreenshot(window, QStringLiteral("phone-mapillary-picture.png"));
}
