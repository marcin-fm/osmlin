#include "tracks/appearance/GpxAppearanceImport.h"

#include <QtTest>

class GpxAppearanceImportTest : public QObject
{
    Q_OBJECT
private slots:
    void mapsAndValidatesExtensions();
    void rejectsInvalidBasicsAndPreservesSplitRules();
};

void GpxAppearanceImportTest::mapsAndValidatesExtensions()
{
    const auto imported = GpxAppearanceImport::fromExtensions({
        {"color_palette", "custom palette"},
        {"coloring_type", "route_info_roadClass"},
        {"color", "#aabbcc"},
        {"width", "24"},
        {"show_arrows", "TrUe"},
        {"show_start_finish", "unexpected"},
        {"line_3d_visualization_by_type", "map_widget_ant_bicycle_power"},
        {"line_style", "dotted"},
        {"line_3d_visualization_position_type", "top_bottom"},
        {"line_3d_visualization_wall_color_type", "none"},
        {"vertical_exaggeration_scale", "2.5"},
        {"elevation_meters", "125"},
        {"split_type", "TIME"},
        {"split_interval", "60"}
    });
    QCOMPARE(imported.appearance, (QVariantMap{
        {"color", "#aabbcc"}, {"coloring", "routeInfo_roadClass"},
        {"exaggeration", "2.5"}, {"fixedHeight", "125"},
        {"gradientPalette", "custom palette"}, {"linePosition", "top_bottom"},
        {"lineStyle", "dotted"}, {"showArrows", true}, {"showStartFinish", false},
        {"visualization", "power"}, {"wallColor", "none"}, {"width", "24"}
    }));
    QCOMPARE(imported.split, (QVariantMap{{"interval", 60.0}, {"type", "time"}}));

    QCOMPARE(GpxAppearanceImport::fromExtensions({{"coloring_type", "altitude"}}).appearance,
             (QVariantMap{{"coloring", "elevation"}}));
    QCOMPARE(GpxAppearanceImport::fromExtensions({{"coloring_type", "route_info_vendor.Mixed"}}).appearance,
             (QVariantMap{{"unsupportedColoring", "route_info_vendor.Mixed"}}));
    QCOMPARE(GpxAppearanceImport::fromExtensions({
                 {"line_3d_visualization_by_type", "none"},
                 {"line_3d_visualization_position_type", "none"}}).appearance,
             (QVariantMap{{"linePosition", "none"}, {"visualization", ""}}));
}

void GpxAppearanceImportTest::rejectsInvalidBasicsAndPreservesSplitRules()
{
    const auto imported = GpxAppearanceImport::fromExtensions({
        {"color", "not a color"}, {"width", "25"}, {"coloring_type", "routeInfo_Surface"},
        {"split_type", "time"}, {"split_interval", "1.5"}
    });
    QCOMPARE(imported.appearance,
             (QVariantMap{{"unsupportedColoring", "routeInfo_Surface"}}));
    QVERIFY(imported.split.isEmpty());

    QCOMPARE(GpxAppearanceImport::fromExtensions({
                 {"split_type", "distance"}, {"split_interval", "1.5"}}).split,
             (QVariantMap{{"interval", 1.5}, {"type", "distance"}}));
    QCOMPARE(GpxAppearanceImport::fromExtensions({
                 {"split_type", "no_split"}, {"split_interval", "-5"}}).split,
             (QVariantMap{{"interval", 0}, {"type", "no_split"}}));
}

QTEST_APPLESS_MAIN(GpxAppearanceImportTest)
#include "GpxAppearanceImportTest.moc"
