#include "StreetImageryTileFixtures.h"
#include "imagery/MapillaryTile.h"
#include "imagery/PanoramaxTile.h"

#include <QTest>
#include <limits>

class StreetImageryTileTest : public QObject
{
    Q_OBJECT
private slots:
    void enforcesTileByteLimit();
    void decodesPanoramaxTiles();
    void decodesHeading_data();
    void decodesHeading();
    void decodesNumericCaptureTime_data();
    void decodesNumericCaptureTime();
    void decodesCaptureDate_data();
    void decodesCaptureDate();
    void usesDateFallback_data();
    void usesDateFallback();
    void decodesMapillaryTiles();
    void mapillaryTimestamps();
    void mapillaryHeadings();
    void mapillarySequences();
    void mapillaryAttribution();
};

void StreetImageryTileTest::enforcesTileByteLimit()
{
    constexpr int limit = StreetImagery::MaxTileBytes;
    OsmAnd::VectorTile::Tile tile;
    auto *layer = tile.add_layers();
    layer->set_version(2);
    // Both providers ignore this layer. Keep both length prefixes below the 2 MiB
    // varint transition when measuring overhead, just as in the final messages.
    auto *name = layer->mutable_name();
    name->assign(limit / 2, 'x');
    const auto overhead = tile.SerializeAsString().size() - name->size();
    QVERIFY(overhead < name->size());
    name->resize(limit - overhead, 'x');
    const auto atLimit = QByteArray::fromStdString(tile.SerializeAsString());
    QCOMPARE(atLimit.size(), limit);
    QVERIFY(Panoramax::decodeTile(atLimit, Panoramax::PictureZoom, 0, 0));
    QVERIFY(Mapillary::decodeTile(atLimit, Mapillary::ImageZoom, 0, 0));

    name->push_back('x');
    const auto overLimit = QByteArray::fromStdString(tile.SerializeAsString());
    QCOMPARE(overLimit.size(), limit + 1);
    QVERIFY(!Panoramax::decodeTile(overLimit, Panoramax::PictureZoom, 0, 0));
    QVERIFY(!Mapillary::decodeTile(overLimit, Mapillary::ImageZoom, 0, 0));
}

void StreetImageryTileTest::decodesPanoramaxTiles()
{
    const QByteArray bytes = sampleTile();
    const auto decoded = Panoramax::decodeTile(bytes, 17, 65536, 65536);
    QVERIFY(decoded.has_value());
    QCOMPARE(decoded->pictures.size(), 1);
    const auto &picture = decoded->pictures.front();
    QCOMPARE(picture.id, QStringLiteral("sample-image"));
    QCOMPARE(picture.capturedAt.toString(Qt::ISODateWithMs), QStringLiteral("2024-07-18T05:48:24.248Z"));
    QCOMPARE(picture.heading.value_or(-1), 45);
    QCOMPARE(picture.sequenceId, QStringLiteral("sample-sequence"));
    QCOMPARE(picture.accountId, QStringLiteral("sample-account"));
    QVERIFY(picture.panorama);
    QVERIFY(qAbs(picture.coordinate.longitude() - 0.001373291) < 0.00000001);
    QVERIFY(qAbs(picture.coordinate.latitude() + 0.001373291) < 0.00000001);
    QCOMPARE(decoded->sequences.size(), 2);
    QCOMPARE(decoded->sequences.front().path.size(), 3);
    QVERIFY(decoded->sequences.front().path.at(2).longitude() < picture.coordinate.longitude());
    QCOMPARE(decoded->sequences.back().path.size(), 2);
    QCOMPARE(decoded->sequences.back().capturedOn, QDate(2024, 7, 18));
    QCOMPARE(decoded->sequences.back().accountId, QStringLiteral("sample-account"));

    const auto overview = Panoramax::decodeTile(bytes, 15, 16384, 16384);
    QVERIFY(overview && overview->pictures.isEmpty());
    QCOMPARE(overview->sequences.size(), 2);
    QVERIFY(!Panoramax::decodeTile(bytes, 14, 0, 0));
    QVERIFY(!Panoramax::decodeTile(bytes, 17, 131072, 0));
    QVERIFY(!Panoramax::decodeTile(bytes.chopped(1), 17, 0, 0));
    const auto empty = Panoramax::decodeTile({}, 17, 0, 0);
    QVERIFY(empty && empty->pictures.isEmpty() && empty->sequences.isEmpty());

}


void StreetImageryTileTest::decodesHeading_data()
{
    QTest::addColumn<int>("fixture");
    QTest::newRow("string") << 0;
    QTest::newRow("bool") << 1;
    QTest::newRow("int") << 2;
    QTest::newRow("signed") << 3;
    QTest::newRow("unsigned") << 4;
    QTest::newRow("double") << 5;
    QTest::newRow("infinite") << 6;
    QTest::newRow("missing") << 7;
}

void StreetImageryTileTest::decodesHeading()
{
    QFETCH(int, fixture);
    const QByteArray bytes = sampleTile();
    OsmAnd::VectorTile::Tile source;
    QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *value = source.mutable_layers(0)->mutable_values(5);
    value->Clear();
    switch (fixture) {
    case 0: value->set_string_value("45"); break;
    case 1: value->set_bool_value(true); break;
    case 2: value->set_int_value(0); break;
    case 3: value->set_sint_value(-15); break;
    case 4: value->set_uint_value(270); break;
    case 5: value->set_double_value(12.5); break;
    case 6: value->set_double_value(std::numeric_limits<double>::infinity()); break;
    case 7: break; // A present protobuf value with no type.
    }
    const auto modified = QByteArray::fromStdString(source.SerializeAsString());
    const auto result = Panoramax::decodeTile(modified, 17, 65536, 65536);
    QVERIFY(result && result->pictures.size() == 1);
    const auto heading = result->pictures.front().heading;
    QCOMPARE(heading.has_value(), fixture >= 2 && fixture <= 5);
    if (heading) {
        const double expected[] = {0, 0, 0, -15, 270, 12.5, 0};
        QCOMPARE(*heading, expected[fixture]);
    }
}

void StreetImageryTileTest::decodesNumericCaptureTime_data()
{
    QTest::addColumn<int>("fixture");
    QTest::newRow("int") << 0;
    QTest::newRow("signed") << 1;
    QTest::newRow("unsigned") << 2;
    QTest::newRow("double") << 3;
    QTest::newRow("overflow") << 4;
    QTest::newRow("infinite") << 5;
    QTest::newRow("fraction") << 6;
    QTest::newRow("bool") << 7;
    QTest::newRow("negative-fraction") << 8;
}

void StreetImageryTileTest::decodesNumericCaptureTime()
{
    QFETCH(int, fixture);
    const QByteArray bytes = sampleTile();
    OsmAnd::VectorTile::Tile source;
    QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *pictures = source.mutable_layers(0);
    auto *value = pictures->mutable_values(1);
    value->Clear();
    switch (fixture) {
    case 0: value->set_int_value(0); break;
    case 1: value->set_sint_value(-86400000); break;
    case 2: value->set_uint_value(1721289600000ULL); break;
    case 3: value->set_double_value(1721289600000.0); break;
    case 4: value->set_uint_value(std::numeric_limits<quint64>::max()); break;
    case 5: value->set_double_value(std::numeric_limits<double>::infinity()); break;
    case 6: value->set_double_value(1.5); break;
    case 7: value->set_bool_value(true); break;
    case 8: value->set_double_value(-1.5); break;
    }
    const auto modified = QByteArray::fromStdString(source.SerializeAsString());
    const auto result = Panoramax::decodeTile(modified, 17, 65536, 65536);
    QVERIFY(result && result->pictures.size() == 1);
    const auto time = result->pictures.front().capturedAt;
    const bool valid = fixture < 4 || fixture == 6 || fixture == 8;
    QCOMPARE(time.isValid(), valid);
    if (valid) {
        const qint64 expected[] = {0, -86400000, 1721289600000LL, 1721289600000LL, 0, 0, 1, 0, -1};
        QCOMPARE(time.toMSecsSinceEpoch(), expected[fixture]);
    }
}

void StreetImageryTileTest::decodesCaptureDate_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("utc");
    const QList<QPair<QByteArray, QByteArray>> dates = {
        {"2024-07-18Z", "2024-07-18T00:00:00.000Z"},
        {"2024-07-18 +02", "2024-07-17T22:00:00.000Z"},
        {"2024-07-18-0530", "2024-07-18T05:30:00.000Z"},
        {"2024-07-18+02:30", "2024-07-17T21:30:00.000Z"},
        {"2024-07-18", "2024-07-18T00:00:00.000Z"},
        {"2024-07-18 07:48:24.248987+02", "2024-07-18T05:48:24.248Z"},
        {"2024-07-18+18:00", "2024-07-17T06:00:00.000Z"},
        {"2024-07-18-18:00", "2024-07-18T18:00:00.000Z"},
        {"2024-07-18+18:01", ""},
        {"2024-07-18-19:00", ""},
        {"2024-07-18+00:99", "2024-07-17T22:21:00.000Z"},
        {"2024-07-18+01:99", "2024-07-17T21:21:00.000Z"},
        {"2024-07-18+17:99", ""},
        {"2024-07-18 07:48+18:00", "2024-07-17T13:48:00.000Z"},
        {"2024-02-30Z", ""},
        {"2024-07-18+99", ""},
        {"2024-07-18garbage", ""}
    };
    for (const auto &date : dates)
        QTest::newRow(date.first.constData()) << date.first << date.second;
}

void StreetImageryTileTest::decodesCaptureDate()
{
    QFETCH(QByteArray, input);
    QFETCH(QByteArray, utc);
    const auto result = Panoramax::decodeTile(sampleTile(input.constData()), 17, 65536, 65536);
    QVERIFY(result && result->pictures.size() == 1);
    const auto actual = result->pictures.front().capturedAt;
    const auto expected = QDateTime::fromString(QString::fromLatin1(utc), Qt::ISODateWithMs);
    QCOMPARE(actual.isValid(), expected.isValid());
    if (expected.isValid())
        QCOMPARE(actual.toMSecsSinceEpoch(), expected.toMSecsSinceEpoch());
}

void StreetImageryTileTest::usesDateFallback_data()
{
    QTest::addColumn<bool>("explicitInvalid");
    QTest::newRow("missing") << false;
    QTest::newRow("invalid") << true;
}

void StreetImageryTileTest::usesDateFallback()
{
    QFETCH(bool, explicitInvalid);
    const QByteArray bytes = sampleTile();
    OsmAnd::VectorTile::Tile source;
    QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *pictures = source.mutable_layers(0);
    auto *feature = pictures->mutable_features(0);
    if (explicitInvalid) {
        pictures->mutable_values(1)->set_string_value("not-a-date");
    } else {
        for (int i = 2; i + 2 < feature->tags_size(); ++i)
            feature->mutable_tags()->Set(i, feature->tags(i + 2));
        feature->mutable_tags()->RemoveLast();
        feature->mutable_tags()->RemoveLast();
    }
    addProperty(pictures, feature, "date", "2024-07-18");
    const auto result = Panoramax::decodeTile(QByteArray::fromStdString(source.SerializeAsString()), 17, 65536, 65536);
    QVERIFY(result && result->pictures.size() == 1);
    const auto time = result->pictures.front().capturedAt;
    QCOMPARE(time.isValid(), !explicitInvalid);
    if (!explicitInvalid) {
        QCOMPARE(time.toUTC().date(), QDate(2024, 7, 18));
        Mapillary::Filters filter;
        filter.from = QDate(2024, 7, 17);
        filter.through = QDate(2024, 7, 19);
        QVERIFY(filter.accepts(result->pictures.front()));
        filter.from = QDate(2025, 1, 1);
        QVERIFY(!filter.accepts(result->pictures.front()));
    }
}

static auto addImageValue(OsmAnd::VectorTile::Tile_Layer *layer, int tagIndex) {
    auto *feature = layer->add_features();
    feature->CopyFrom(layer->features(0));
    feature->set_tags(tagIndex, layer->values_size());
    return layer->add_values();
}

void StreetImageryTileTest::mapillaryTimestamps()
{
    const auto bytes = sampleMapillaryTile();
    OsmAnd::VectorTile::Tile malformedTile;
    QVERIFY(malformedTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *images = malformedTile.mutable_layers(0);
    constexpr int timestampTag = 5;
    for (const double bad : {1e100, -1.5, std::numeric_limits<double>::infinity()}) {
        addImageValue(images, timestampTag)->set_double_value(bad);
    }
    addImageValue(images, timestampTag)->set_uint_value(std::numeric_limits<quint64>::max());
    for (const bool bad : {false, true}) {
        addImageValue(images, timestampTag)->set_bool_value(bad);
    }
    for (const auto *bad : {"1721289600000", "not-a-timestamp"}) {
        addImageValue(images, timestampTag)->set_string_value(bad);
    }
    addImageValue(images, timestampTag)->set_uint_value(0);
    addImageValue(images, timestampTag)->set_double_value(1721289600000.75);
    addImageValue(images, timestampTag)->set_int_value(12);
    addImageValue(images, timestampTag)->set_sint_value(13);
    addImageValue(images, timestampTag)->set_float_value(14.5f);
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
}

void StreetImageryTileTest::mapillaryHeadings()
{
    const auto bytes = sampleMapillaryTile();
    constexpr int headingTag = 7;
    OsmAnd::VectorTile::Tile headingTile;
    QVERIFY(headingTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *headingImages = headingTile.mutable_layers(0);
    addImageValue(headingImages, headingTag)->set_string_value("45");
    addImageValue(headingImages, headingTag)->set_bool_value(true);
    addImageValue(headingImages, headingTag)->set_int_value(0);
    addImageValue(headingImages, headingTag)->set_sint_value(-15);
    addImageValue(headingImages, headingTag)->set_uint_value(270);
    addImageValue(headingImages, headingTag)->set_float_value(12.5);
    addImageValue(headingImages, headingTag)->set_double_value(std::numeric_limits<double>::infinity());
    addImageValue(headingImages, headingTag)->set_string_value("invalid");
    addImageValue(headingImages, headingTag)->set_double_value(std::numeric_limits<double>::quiet_NaN());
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
}

void StreetImageryTileTest::mapillarySequences()
{
    const auto bytes = sampleMapillaryTile();
    constexpr int sequenceTag = 3;
    OsmAnd::VectorTile::Tile sequenceTile;
    QVERIFY(sequenceTile.ParseFromArray(bytes.constData(), int(bytes.size())));
    auto *sequenceImages = sequenceTile.mutable_layers(0);
    addImageValue(sequenceImages, sequenceTag)->set_uint_value(42);
    addImageValue(sequenceImages, sequenceTag)->set_bool_value(true);
    addImageValue(sequenceImages, sequenceTag)->set_string_value("");
    addImageValue(sequenceImages, sequenceTag)->set_string_value("another");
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
}

void StreetImageryTileTest::mapillaryAttribution()
{
    const auto bytes = sampleMapillaryTile();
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
}

void StreetImageryTileTest::decodesMapillaryTiles()
{
    const auto bytes = sampleMapillaryTile();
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

    const auto panoramax = Panoramax::decodeTile(bytes, Panoramax::PictureZoom, 8192, 8192);
    QVERIFY(panoramax && panoramax->pictures.isEmpty() && panoramax->sequences.isEmpty());
}

QTEST_APPLESS_MAIN(StreetImageryTileTest)
#include "StreetImageryTileTest.moc"
