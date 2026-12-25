#include "tracks/appearance/TrackPaletteFiles.h"
#include "tracks/appearance/TrackAppearancePolicy.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

namespace {
bool put(const QString &directory, const QString &name, const QByteArray &text)
{
    QFile file(QDir(directory).filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
}
}

class TrackPaletteFilesTest : public QObject {
    Q_OBJECT
private slots:
    void listsNamesByColoring();
    void fixedSlopeShadowsRelativeSlope();
    void relativeSlopeIsUsedOnlyWithoutFixedFile();
    void parsesSlopeNaNStop();
    void rejectsNaNForSpeedAndElevation();
    void rejectsFixedSlopeStopsOutsideRange();
    void rejectsMalformedStopSets_data();
    void rejectsMalformedStopSets();
    void sortsInteriorStopsWithoutAddingEndpoints();
    void batchAppearanceValidation();
    void appearanceValidationPreservesDistinctRules();
    void normalizesRestoredAppearanceOnce();
};

void TrackPaletteFilesTest::batchAppearanceValidation()
{
    using namespace TrackAppearancePolicy;
    const QVariantMap valid{{"color", "#aabbcc"}, {"width", "24"}, {"coloring", "routeInfo_surface"},
                            {"showArrows", true}, {"visualization", "sensor_speed"},
                            {"lineStyle", "dashed"}, {"linePosition", "top_bottom"},
                            {"wallColor", "upward_gradient"}, {"exaggeration", 10000},
                            {"fixedHeight", 0.1}, {"gradientPalette", "my palette"},
                            {"split", QVariantMap{{"type", "distance"}, {"interval", 2.5}}}};
    const auto accepted = validateBatch(valid);
    QCOMPARE(accepted.error, BatchError::None);
    QCOMPARE(accepted.split, (QVariantMap{{"type", "distance"}, {"interval", 2.5}}));

    for (const QVariantMap &invalid : {
             QVariantMap{{"unknown", true}}, QVariantMap{{"showArrows", 1}},
             QVariantMap{{"lineStyle", ""}}, QVariantMap{{"gradientPalette", "../bad"}},
             QVariantMap{{"gradientPalette", "bad\\name"}}, QVariantMap{{"fixedHeight", 0}},
             QVariantMap{{"exaggeration", std::numeric_limits<double>::infinity()}},
             QVariantMap{{"visualization", "invalid"}}, QVariantMap{{"width", "25"}}}) {
        QCOMPARE(validateBatch(invalid).error, BatchError::Appearance);
    }
    QCOMPARE(validateBatch({{"split", QVariantMap{{"type", "time"}, {"interval", 1.5}}}}).error,
             BatchError::Interval);
    QCOMPARE(validateBatch({{"split", QVariantMap{{"type", "no_split"}, {"interval", -5}}}}).split,
             (QVariantMap{{"type", "no_split"}, {"interval", 0}}));
    // Basic values are checked first; otherwise sorted keys decide the first error.
    QCOMPARE(validateBatch({{"color", "invalid color"}, {"split", QVariantMap{}}}).error,
             BatchError::Appearance);
    QCOMPARE(validateBatch({{"split", QVariantMap{}}, {"unknown", true}}).error, BatchError::Interval);
    QCOMPARE(validateBatch({{"lineStyle", ""}, {"split", QVariantMap{}}}).error, BatchError::Appearance);
}

void TrackPaletteFilesTest::appearanceValidationPreservesDistinctRules()
{
    using namespace TrackAppearancePolicy;
    QVERIFY(validColor(""));
    QVERIFY(!validColor("not a color"));
    QVERIFY(validWidth(""));
    QVERIFY(validWidth("thin"));
    QVERIFY(validWidth("1"));
    QVERIFY(validWidth("24"));
    QVERIFY(!validWidth("0"));
    QVERIFY(!validWidth("25"));
    QVERIFY(gradientColoring(""));
    QVERIFY(gradientColoring("elevation"));
    QVERIFY(!gradientColoring("routeInfo_surface"));
    QVERIFY(routeInfoColoring("routeInfo_surface"));
    QVERIFY(!routeInfoColoring("routeInfo_unknown"));
    QVERIFY(!gradientColoring("altitude"));
}

void TrackPaletteFilesTest::normalizesRestoredAppearanceOnce()
{
    using namespace TrackAppearancePolicy;
    const auto both = restoredAppearance("#80665544", "12");
    QVERIFY(both.hasValue);
    QCOMPARE(both.color, QStringLiteral("#80665544"));
    QCOMPARE(both.width, QStringLiteral("12"));

    const auto colorOnly = restoredAppearance("#123456", "unsupported");
    QVERIFY(colorOnly.hasValue);
    QCOMPARE(colorOnly.color, QStringLiteral("#ff123456"));
    QVERIFY(colorOnly.width.isEmpty());

    const auto widthOnly = restoredAppearance("not a color", "thin");
    QVERIFY(widthOnly.hasValue);
    QVERIFY(widthOnly.color.isEmpty());
    QCOMPARE(widthOnly.width, QStringLiteral("thin"));
    QVERIFY(!restoredAppearance("not a color", "unsupported").hasValue);
}

void TrackPaletteFilesTest::listsNamesByColoring()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto dir = temp.path();
    QVERIFY(put(dir, "route_speed_walk.txt", "0,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_speed_fixed_walk.txt", "0,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_elevation_height.txt", "0,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_elevation_fixed_height.txt", "0,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_slope_fixed_grade.txt", "-1,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_relative_slope_relative.txt", "-1,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_slope_shared.txt", "-1,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(dir, "route_relative_slope_shared.txt", "-1,1,2,3\n1,4,5,6\n"));

    QCOMPARE(TrackPaletteFiles::names(dir, "speed"), QStringList{"walk"});
    QCOMPARE(TrackPaletteFiles::names(dir, "elevation"), QStringList{"height"});
    QCOMPARE(TrackPaletteFiles::names(dir, "slope"),
             (QStringList{"fixed_grade", "shared", "relative"}));
    QCOMPARE(TrackPaletteFiles::names(dir, "route_info_surface"), QStringList{});
}

void TrackPaletteFilesTest::fixedSlopeShadowsRelativeSlope()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto dir = temp.path();
    QVERIFY(put(dir, "route_slope_shared.txt", "-5,10,20,30\n5,40,50,60\n"));
    QVERIFY(put(dir, "route_relative_slope_shared.txt", "-1,1,2,3\n1,4,5,6\n"));

    const auto palette = TrackPaletteFiles::load(dir, "slope", "shared");
    QCOMPARE(palette.stops,
             (TrackPaletteFiles::Stops{{-5, QColor(10, 20, 30)},
                                       {5, QColor(40, 50, 60)}}));
    QVERIFY(!palette.relativeSlope);
}

void TrackPaletteFilesTest::relativeSlopeIsUsedOnlyWithoutFixedFile()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto dir = temp.path();
    QVERIFY(put(dir, "route_relative_slope_grade.txt", "-1,1,2,3\n1,4,5,6\n"));

    const auto relative = TrackPaletteFiles::load(dir, "slope", "grade");
    QCOMPARE(relative.stops,
             (TrackPaletteFiles::Stops{{-1, QColor(1, 2, 3)},
                                       {1, QColor(4, 5, 6)}}));
    QVERIFY(relative.relativeSlope);

    QVERIFY(put(dir, "route_slope_grade.txt", "not-a-stop,1,2,3\n"));
    const auto malformedFixed = TrackPaletteFiles::load(dir, "slope", "grade");
    QVERIFY(malformedFixed.stops.isEmpty());
    QVERIFY(!malformedFixed.relativeSlope);
    QCOMPARE(TrackPaletteFiles::names(dir, "slope").count("grade"), 1);

    QVERIFY(QFile::remove(QDir(dir).filePath("route_slope_grade.txt")));
    QVERIFY(QFile::link(QDir(dir).filePath("no-such-target"),
                        QDir(dir).filePath("route_slope_grade.txt")));
    const auto danglingFixed = TrackPaletteFiles::load(dir, "slope", "grade");
    QVERIFY(danglingFixed.stops.isEmpty());
    QVERIFY(!danglingFixed.relativeSlope);
    QVERIFY(!TrackPaletteFiles::names(dir, "slope").contains("grade"));
}

void TrackPaletteFilesTest::parsesSlopeNaNStop()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(put(temp.path(), "route_slope_grade.txt",
                "NaN,200,201,202,203\n5,1,2,3\n-5,4,5,6\n"));

    const auto palette = TrackPaletteFiles::load(temp.path(), "slope", "grade");
    QCOMPARE(palette.stops,
             (TrackPaletteFiles::Stops{{-5, QColor(4, 5, 6)},
                                       {5, QColor(1, 2, 3)}}));
    QCOMPARE(palette.missingColor, QColor(200, 201, 202, 203).rgba());
    QVERIFY(!palette.relativeSlope);
}

void TrackPaletteFilesTest::rejectsNaNForSpeedAndElevation()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(put(temp.path(), "route_speed_walk.txt", "NaN,200,201,202\n0,1,2,3\n1,4,5,6\n"));
    QVERIFY(put(temp.path(), "route_elevation_height.txt",
                "NaN,200,201,202\n0,1,2,3\n1,4,5,6\n"));

    QVERIFY(TrackPaletteFiles::load(temp.path(), "speed", "walk").stops.isEmpty());
    QVERIFY(TrackPaletteFiles::load(temp.path(), "elevation", "height").stops.isEmpty());
}

void TrackPaletteFilesTest::rejectsFixedSlopeStopsOutsideRange()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(put(temp.path(), "route_slope_grade.txt", "-5.0001,1,2,3\n5,4,5,6\n"));
    QVERIFY(TrackPaletteFiles::load(temp.path(), "slope", "grade").stops.isEmpty());

    QVERIFY(put(temp.path(), "route_slope_grade.txt", "-5,1,2,3\n5.0001,4,5,6\n"));
    QVERIFY(TrackPaletteFiles::load(temp.path(), "slope", "grade").stops.isEmpty());
}

void TrackPaletteFilesTest::rejectsMalformedStopSets_data()
{
    QTest::addColumn<QByteArray>("contents");
    QTest::newRow("one-stop") << QByteArray("0.25,1,2,3\n");
    QTest::newRow("non-adjacent-duplicate")
        << QByteArray("0.25,1,2,3\n0.75,4,5,6\n0.25,7,8,9\n");
    QTest::newRow("infinite-stop")
        << QByteArray("0.25,1,2,3\ninf,4,5,6\n0.75,7,8,9\n");
}

void TrackPaletteFilesTest::rejectsMalformedStopSets()
{
    QFETCH(QByteArray, contents);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(put(temp.path(), "route_elevation_grade.txt", contents));

    QVERIFY(TrackPaletteFiles::load(temp.path(), "elevation", "grade").stops.isEmpty());
}

void TrackPaletteFilesTest::sortsInteriorStopsWithoutAddingEndpoints()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(put(temp.path(), "route_elevation_grade.txt",
                "0.75,4,5,6\n0.25,1,2,3\n"));

    const auto palette = TrackPaletteFiles::load(temp.path(), "elevation", "grade");
    QCOMPARE(palette.stops,
             (TrackPaletteFiles::Stops{{0.25, QColor(1, 2, 3)},
                                       {0.75, QColor(4, 5, 6)}}));
}

QTEST_APPLESS_MAIN(TrackPaletteFilesTest)
#include "TrackPaletteFilesTest.moc"
