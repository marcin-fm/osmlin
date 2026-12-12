#include "MapViewTest.h"

#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "imagery/MapillaryTile.h"
#include "map/MapView.h"
#include "imagery/PanoramaxTile.h"
#include "imagery/StreetImageryLayer.h"
#include "mapview/imagery/StreetImageryTileServer.h"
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

namespace {

QByteArray sampleMapillaryTile(bool withNeighbors = false, const char *sequence = "river")
{
    using namespace OsmAnd::VectorTile;
    Tile tile;
    auto *images = tile.add_layers();
    images->set_name("image");
    images->set_version(2);
    images->set_extent(4096);
    auto *picture = images->add_features();
    picture->set_type(Tile_GeomType_POINT);
    for (const int word : {9, 4096, 4096})
        picture->add_geometry(word);
    const auto tag = [images, picture](const char *name) {
        picture->add_tags(images->keys_size());
        picture->add_tags(images->values_size());
        images->add_keys(name);
        return images->add_values();
    };
    tag("id")->set_uint_value(9007199254740993ULL);
    tag("sequence_id")->set_string_value(sequence);
    tag("captured_at")->set_uint_value(1721289600000ULL);
    tag("compass_angle")->set_double_value(112.5);
    tag("is_pano")->set_bool_value(true);
    if (withNeighbors) {
        auto *neighbor = images->add_features();
        neighbor->CopyFrom(*picture);
        neighbor->set_tags(1, images->values_size());
        images->add_values()->set_uint_value(42);
        neighbor->set_tags(5, images->values_size());
        images->add_values()->set_uint_value(1721376000000ULL);
    }
    auto *incomplete = images->add_features();
    incomplete->CopyFrom(*picture);
    incomplete->mutable_tags()->RemoveLast();
    incomplete->mutable_tags()->RemoveLast();

    auto *sequences = tile.add_layers();
    sequences->set_name("sequence");
    sequences->set_version(2);
    sequences->set_extent(4096);
    auto *line = sequences->add_features();
    line->set_type(Tile_GeomType_LINESTRING);
    for (const int word : {9, 0, 0, 10, 4096, 4096})
        line->add_geometry(word);
    return QByteArray::fromStdString(tile.SerializeAsString());
}

}

void MapViewTest::navigatesLoadedImagerySequence()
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

void MapViewTest::retriesFailedImageryTile()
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

void MapViewTest::decodesMapillaryTiles()
{
    const auto bytes = sampleMapillaryTile();
    OsmAnd::VectorTile::Tile malformedTile;
    QVERIFY(malformedTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *images = malformedTile.mutable_layers(0);
    for (const double bad : {1e100, -1.5, std::numeric_limits<double>::infinity()}) {
        auto *feature = images->add_features();
        feature->CopyFrom(images->features(0));
        feature->set_tags(5, images->values_size());
        images->add_values()->set_double_value(bad);
    }
    auto *oversized = images->add_features();
    oversized->CopyFrom(images->features(0));
    oversized->set_tags(5, images->values_size());
    images->add_values()->set_uint_value(std::numeric_limits<quint64>::max());
    for (const bool bad : {false, true}) {
        auto *feature = images->add_features();
        feature->CopyFrom(images->features(0));
        feature->set_tags(5, images->values_size());
        images->add_values()->set_bool_value(bad);
    }
    for (const auto *bad : {"1721289600000", "not-a-timestamp"}) {
        auto *feature = images->add_features();
        feature->CopyFrom(images->features(0));
        feature->set_tags(5, images->values_size());
        images->add_values()->set_string_value(bad);
    }
    auto *epoch = images->add_features();
    epoch->CopyFrom(images->features(0));
    epoch->set_tags(5, images->values_size());
    images->add_values()->set_uint_value(0);
    auto *fraction = images->add_features();
    fraction->CopyFrom(images->features(0));
    fraction->set_tags(5, images->values_size());
    images->add_values()->set_double_value(1721289600000.75);
    for (int kind = 0; kind < 3; ++kind) {
        auto *feature = images->add_features();
        feature->CopyFrom(images->features(0));
        feature->set_tags(5, images->values_size());
        auto *value = images->add_values();
        if (kind == 0)
            value->set_int_value(12);
        else if (kind == 1)
            value->set_sint_value(13);
        else
            value->set_float_value(14.5f);
    }
    const auto checked = Mapillary::decodeTile(QByteArray::fromStdString(malformedTile.SerializeAsString()),
                                               Mapillary::ImageZoom, 8192, 8192);
    QVERIFY(checked);
    QCOMPARE(checked->pictures.size(), 6);
    QCOMPARE(checked->pictures.first().capturedAt.toMSecsSinceEpoch(), 1721289600000LL);
    QCOMPARE(checked->pictures.at(1).capturedAt.toMSecsSinceEpoch(), 0LL);
    QCOMPARE(checked->pictures.at(2).capturedAt.toMSecsSinceEpoch(), 1721289600000LL);
    QCOMPARE(checked->pictures.at(3).capturedAt.toMSecsSinceEpoch(), 12LL);
    QCOMPARE(checked->pictures.at(4).capturedAt.toMSecsSinceEpoch(), 13LL);
    QCOMPARE(checked->pictures.at(5).capturedAt.toMSecsSinceEpoch(), 14LL);
    OsmAnd::VectorTile::Tile headingTile;
    QVERIFY(headingTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *headingImages = headingTile.mutable_layers(0);
    for (int kind = 0; kind < 9; ++kind) {
        auto *feature = headingImages->add_features();
        feature->CopyFrom(headingImages->features(0));
        feature->set_tags(7, headingImages->values_size());
        auto *value = headingImages->add_values();
        switch (kind) {
        case 0: value->set_string_value("45"); break;
        case 1: value->set_bool_value(true); break;
        case 2: value->set_int_value(0); break;
        case 3: value->set_sint_value(-15); break;
        case 4: value->set_uint_value(270); break;
        case 5: value->set_float_value(12.5); break;
        case 6: value->set_double_value(std::numeric_limits<double>::infinity()); break;
        case 7: value->set_string_value("invalid"); break;
        case 8: value->set_double_value(std::numeric_limits<double>::quiet_NaN()); break;
        }
    }
    auto *withoutHeading = headingImages->add_features();
    withoutHeading->CopyFrom(headingImages->features(0));
    withoutHeading->set_tags(6, withoutHeading->tags(8));
    withoutHeading->set_tags(7, withoutHeading->tags(9));
    withoutHeading->mutable_tags()->RemoveLast();
    withoutHeading->mutable_tags()->RemoveLast();
    const auto headings = Mapillary::decodeTile(QByteArray::fromStdString(headingTile.SerializeAsString()),
                                               Mapillary::ImageZoom, 8192, 8192);
    QVERIFY(headings);
    QCOMPARE(headings->pictures.size(), 5);
    QCOMPARE(headings->sequences.size(), 1);
    QCOMPARE(headings->pictures.at(1).heading, std::optional<double>(0));
    QCOMPARE(headings->pictures.at(2).heading, std::optional<double>(-15));
    QCOMPARE(headings->pictures.at(3).heading, std::optional<double>(270));
    QCOMPARE(headings->pictures.at(4).heading, std::optional<double>(12.5));
    OsmAnd::VectorTile::Tile sequenceTile;
    QVERIFY(sequenceTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *sequenceImages = sequenceTile.mutable_layers(0);
    for (int kind = 0; kind < 4; ++kind) {
        auto *feature = sequenceImages->add_features();
        feature->CopyFrom(sequenceImages->features(0));
        feature->set_tags(3, sequenceImages->values_size());
        auto *value = sequenceImages->add_values();
        switch (kind) {
        case 0: value->set_uint_value(42); break;
        case 1: value->set_bool_value(true); break;
        case 2: value->set_string_value(""); break;
        case 3: value->set_string_value("another"); break;
        }
    }
    auto *withoutSequence = sequenceImages->add_features();
    withoutSequence->CopyFrom(sequenceImages->features(0));
    for (int i = 2; i + 2 < withoutSequence->tags_size(); ++i)
        withoutSequence->set_tags(i, withoutSequence->tags(i + 2));
    withoutSequence->mutable_tags()->RemoveLast();
    withoutSequence->mutable_tags()->RemoveLast();
    const auto sequenceTypes = Mapillary::decodeTile(QByteArray::fromStdString(sequenceTile.SerializeAsString()),
                                                    Mapillary::ImageZoom, 8192, 8192);
    QVERIFY(sequenceTypes);
    QCOMPARE(sequenceTypes->pictures.size(), 4);
    QCOMPARE(sequenceTypes->pictures.at(0).sequenceId, QStringLiteral("river"));
    QVERIFY(sequenceTypes->pictures.at(1).sequenceId.isEmpty());
    QCOMPARE(sequenceTypes->pictures.at(2).sequenceId, QStringLiteral("another"));
    QVERIFY(sequenceTypes->pictures.at(3).sequenceId.isEmpty());
    QCOMPARE(sequenceTypes->sequences.size(), 1);
    const auto overview = Mapillary::decodeTile(bytes, Mapillary::SequenceZoom, 4096, 4096);
    QVERIFY(overview);
    QCOMPARE(overview->pictures.size(), 0);
    QCOMPARE(overview->sequences.size(), 1);
    QCOMPARE(overview->sequences.first().path.size(), 2);

    const auto detail = Mapillary::decodeTile(bytes, Mapillary::ImageZoom, 8192, 8192);
    QVERIFY(detail);
    QCOMPARE(detail->pictures.size(), 1);
    QCOMPARE(detail->sequences.size(), 1);
    const auto &picture = detail->pictures.first();
    QCOMPARE(picture.id, QStringLiteral("9007199254740993"));
    QCOMPARE(picture.sequenceId, QStringLiteral("river"));
    QCOMPARE(picture.capturedAt.date(), QDate(2024, 7, 18));
    QCOMPARE(picture.heading, std::optional<double>(112.5));
    QVERIFY(picture.panorama);
    QVERIFY(picture.accountId.isEmpty());
    QCOMPARE(picture.coordinate, detail->sequences.first().path.last());

    Mapillary::Filters filters{QDate(2024, 7, 18), QDate(2024, 7, 18), true};
    QVERIFY(filters.accepts(picture));
    auto flat = picture;
    flat.panorama = false;
    QVERIFY(!filters.accepts(flat));
    filters.panoramaOnly = false;
    QVERIFY(filters.accepts(flat));
    filters.through = QDate(2024, 7, 17);
    QVERIFY(!filters.accepts(picture));
    QVERIFY(!Mapillary::decodeTile(bytes, Mapillary::ImageDisplayZoom, 8192, 8192));
    QVERIFY(!Mapillary::decodeTile(bytes, Mapillary::ImageZoom, -1, 8192));
    QVERIFY(!Mapillary::decodeTile(bytes.chopped(1), Mapillary::ImageZoom, 8192, 8192));

    OsmAnd::VectorTile::Tile creators;
    QVERIFY(creators.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto addOrganization = [](OsmAnd::VectorTile::Tile_Layer *layer) {
        auto *feature = layer->mutable_features(0);
        feature->add_tags(layer->keys_size());
        feature->add_tags(layer->values_size());
        layer->add_keys("organization_id");
        layer->add_values()->set_uint_value(777);
    };
    auto addCreator = [](OsmAnd::VectorTile::Tile_Layer *layer) {
        auto *feature = layer->add_features();
        feature->CopyFrom(layer->features(0));
        feature->add_tags(layer->keys_size());
        feature->add_tags(layer->values_size());
        layer->add_keys("creator_id");
        return layer->add_values();
    };
    auto *creatorImages = creators.mutable_layers(0);
    auto *creatorSequences = creators.mutable_layers(1);
    addOrganization(creatorImages);
    addOrganization(creatorSequences);
    addCreator(creatorImages)->set_uint_value(9007199254740993ULL);
    addCreator(creatorSequences)->set_string_value("42");
    const auto attributed = Mapillary::decodeTile(
        QByteArray::fromStdString(creators.SerializeAsString()), Mapillary::ImageZoom, 8192, 8192);
    QVERIFY(attributed);
    QCOMPARE(attributed->pictures.size(), 2);
    QCOMPARE(attributed->sequences.size(), 2);
    QVERIFY(attributed->pictures.at(0).accountId.isEmpty());
    QVERIFY(attributed->sequences.at(0).accountId.isEmpty());
    QCOMPARE(attributed->pictures.at(1).accountId, QStringLiteral("9007199254740993"));
    QCOMPARE(attributed->sequences.at(1).accountId, QStringLiteral("42"));

    // Both decoder features share an ID; the map layer deduplicates them.
    // Keep only the attributed feature in each layer for the reload check.
    creators.mutable_layers(0)->mutable_features()->DeleteSubrange(0, 1);
    creators.mutable_layers(1)->mutable_features()->DeleteSubrange(0, 1);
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

    const auto panoramax = Panoramax::decodeTile(bytes, Panoramax::PictureZoom, 8192, 8192);
    QVERIFY(panoramax && panoramax->pictures.isEmpty() && panoramax->sequences.isEmpty());
}

void MapViewTest::loadsMapillaryWithFilters()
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

void MapViewTest::persistsMapillaryProviderAcrossPluginRestart()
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

void MapViewTest::opensMapillaryPictureWithTouch()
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
    engine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("mapillary"), QVariant::fromValue(&layer)},
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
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
        const QPoint point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(item("mapillarySettings"));
    QTRY_VERIFY(item("showMapillary") && item("showMapillary")->isVisible());
    tap(item("showMapillary"));
    QTRY_VERIFY(layer.showOnMap());
    QTRY_VERIFY(item("mapillaryPanoramasOnly") && item("applyMapillaryFilters"));
    tap(item("mapillaryPanoramasOnly"));
    QVERIFY(item("mapillaryFrom") && item("mapillaryThrough"));
    item("mapillaryFrom")->setProperty("text", QStringLiteral("2024-07-19"));
    item("mapillaryThrough")->setProperty("text", QStringLiteral("2024-07-18"));
    tap(item("applyMapillaryFilters"));
    QTRY_VERIFY(item("mapillaryFilterError") && item("mapillaryFilterError")->isVisible());
    QVERIFY(!layer.panoramaOnly());
    item("mapillaryFrom")->setProperty("text", QStringLiteral("0099-12-15"));
    tap(item("pickMapillaryFrom"));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 99);
    QVERIFY(item("imageryMonthHeading")->property("text").toString().contains(QStringLiteral("0099")));
    tap(item("imageryNextMonth"));
    QTRY_COMPARE(item("imageryMonthGrid")->property("year").toInt(), 100);
    QCOMPARE(item("imageryMonthGrid")->property("month").toInt(), 0);
    tap(item("imageryPreviousMonth"));
    QTRY_COMPARE(item("imageryMonthGrid")->property("year").toInt(), 99);
    QCOMPARE(item("imageryMonthGrid")->property("month").toInt(), 11);
    tap(item("imageryDateCancel"));
    QCOMPARE(item("mapillaryFrom")->property("text").toString(), QStringLiteral("0099-12-15"));
    item("mapillaryFrom")->setProperty("text", QStringLiteral("0001-01-15"));
    tap(item("pickMapillaryFrom"));
    QTRY_VERIFY(item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 1);
    QVERIFY(!item("imageryPreviousMonth")->isEnabled());
    tap(item("imageryNextMonth"));
    QTRY_COMPARE(item("imageryMonthGrid")->property("month").toInt(), 1);
    QVERIFY(item("imageryPreviousMonth")->isEnabled());
    tap(item("imageryDateCancel"));
    QCOMPARE(item("mapillaryFrom")->property("text").toString(), QStringLiteral("0001-01-15"));
    item("mapillaryFrom")->setProperty("text", QStringLiteral("9999-12-15"));
    tap(item("pickMapillaryFrom"));
    QTRY_VERIFY(item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imageryMonthGrid")->property("year").toInt(), 9999);
    QVERIFY(!item("imageryNextMonth")->isEnabled());
    const QString selectedBoundary = item("imagerySelectedDate")->property("text").toString();
    saveScreenshot(window, QStringLiteral("phone-mapillary-picker-upper-boundary.png"));
    auto *grid = item("imageryMonthGrid");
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
    tap(invalidCell);
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), selectedBoundary);
    QVERIFY(QMetaObject::invokeMethod(item("imageryMonthGrid"), "clicked",
                                     Q_ARG(QDateTime, QDateTime(QDate(10000, 1, 1), QTime(12, 0), Qt::UTC))));
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), selectedBoundary);
    tap(item("imageryPreviousMonth"));
    QTRY_COMPARE(item("imageryMonthGrid")->property("month").toInt(), 10);
    QVERIFY(item("imageryNextMonth")->isEnabled());
    tap(item("imageryDateCancel"));
    QCOMPARE(item("mapillaryFrom")->property("text").toString(), QStringLiteral("9999-12-15"));
    item("mapillaryFrom")->setProperty("text", QStringLiteral("2024-07-18"));
    tap(item("pickMapillaryFrom"));
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-18"));
    QTRY_VERIFY(item("imageryDay-2024-07-17"));
    tap(item("imageryDay-2024-07-17"));
    QTRY_COMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-17"));
    saveScreenshot(window, QStringLiteral("phone-mapillary-date-picker.png"));
    auto *keyboardDay = item("imageryDay-2024-07-16");
    QVERIFY(keyboardDay && keyboardDay->activeFocusOnTab());
    keyboardDay->forceActiveFocus();
    QTRY_VERIFY(keyboardDay->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-16"));
    tap(item("imageryDateAccept"));
    tap(item("pickMapillaryThrough"));
    QTRY_VERIFY(item("imageryMonthGrid")->isVisible());
    tap(item("imageryDateAccept"));
    tap(item("applyMapillaryFilters"));
    QTRY_VERIFY(layer.panoramaOnly());
    QCOMPARE(layer.from(), QDate(2024, 7, 16));
    QCOMPARE(layer.through(), QDate(2024, 7, 18));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    window->grabWindow();
    const QSignalSpy selected(map, &MapView::mapillaryPictureSelected);
    tap(map);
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
    tap(item("retryImageryPhoto"));
    QTRY_COMPARE(item("imageryPhoto")->property("status").toInt(), 1);
    QVERIFY(std::any_of(server.requests.cbegin(), server.requests.cend(), [](const auto &request) {
        return request.startsWith("/tiles/photo?") && request.contains("photo_id=9007199254740993");
    }));
    saveScreenshot(window, QStringLiteral("phone-mapillary-picture.png"));
}
