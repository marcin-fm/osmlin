#include "tracks/appearance/TrackPaletteFiles.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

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
};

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

QTEST_APPLESS_MAIN(TrackPaletteFilesTest)
#include "TrackPaletteFilesTest.moc"
