#include "StreetImageryTileFixtures.h"

void addProperty(Tile_Layer *layer, Tile_Feature *feature, const char *name, const char *text)
{
    feature->add_tags(layer->keys_size());
    feature->add_tags(layer->values_size());
    layer->add_keys(name);
    layer->add_values()->set_string_value(text);
}
QByteArray sampleTile(const char *timestamp,
                      const char *sequenceDate, const char *sequenceTimestamp,
                      const char *sequenceType, bool omitPictureDate)
{
    OsmAnd::VectorTile::Tile tile;
    auto *pictures = tile.add_layers();
    pictures->set_name("pictures");
    pictures->set_version(2);
    pictures->set_extent(1024);
    auto *image = pictures->add_features();
    image->set_type(OsmAnd::VectorTile::Tile_GeomType_POINT);
    image->add_geometry(9);
    image->add_geometry(1024);
    image->add_geometry(1024);
    addProperty(pictures, image, "id", "sample-image");
    if (!omitPictureDate)
        addProperty(pictures, image, timestamp ? "ts" : "date", timestamp ? timestamp : "2024-07-18");
    addProperty(pictures, image, "type", "equirectangular");
    addProperty(pictures, image, "first_sequence", "sample-sequence");
    addProperty(pictures, image, "account_id", "sample-account");
    image->add_tags(pictures->keys_size());
    image->add_tags(pictures->values_size());
    pictures->add_keys("heading");
    pictures->add_values()->set_float_value(45);

    auto *truncated = pictures->add_features();
    truncated->set_type(OsmAnd::VectorTile::Tile_GeomType_POINT);
    truncated->add_geometry(9);
    truncated->add_geometry(2);
    addProperty(pictures, truncated, "id", "truncated");

    auto *sequences = tile.add_layers();
    sequences->set_name("sequences");
    sequences->set_version(2);
    sequences->set_extent(1024);
    auto *line = sequences->add_features();
    line->set_type(OsmAnd::VectorTile::Tile_GeomType_LINESTRING);
    for (const int word : {9, 0, 0, 18, 1024, 1024, 511, 0, 9, 1024, 0, 10, 0, 511})
        line->add_geometry(word);
    addProperty(sequences, line, "date", sequenceDate);
    if (sequenceTimestamp)
        addProperty(sequences, line, "ts", sequenceTimestamp);
    addProperty(sequences, line, "account_id", "sample-account");
    if (sequenceType)
        addProperty(sequences, line, "type", sequenceType);
    return QByteArray::fromStdString(tile.SerializeAsString());
}


QByteArray sampleMapillaryTile(bool withNeighbors, const char *sequence)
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
