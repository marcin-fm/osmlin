#include <OsmAndCore/QtExtensions.h>

#include "tracks/rendering/TrackRenderAppearance.h"

#include <QtTest>
#include <limits>

class TrackRenderAppearanceTest : public QObject
{
    Q_OBJECT
private slots:
    void rendersDefaultSlopeColors();
    void preservesColorsWithoutMatchingSlopes();
    void colorsSpeedWallsPerSegment();
    void colorsSlopeWallsAcrossRepeatedPoints();
};

void TrackRenderAppearanceTest::rendersDefaultSlopeColors()
{
    Tracks::Segment segment{};
    segment.points = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
    TrackSlopeDisplay::TrackSlopes slopes;
    slopes.segments = {{-0.15, -0.05, 0, 0.15, std::numeric_limits<double>::quiet_NaN()}};

    const auto rendered = TrackRenderAppearance::apply(
        {segment}, {{"coloring", "slope"}}, {}, &slopes);
    QCOMPARE(rendered.size(), 1);
    QCOMPARE(rendered.first().colors,
             (QList<quint32>{0xff00ffff, 0xff2eb900, 0xffc8c8c8, 0xffff0101, 0xffc8c8c8}));
    QVERIFY(segment.colors.isEmpty());
}

void TrackRenderAppearanceTest::preservesColorsWithoutMatchingSlopes()
{
    Tracks::Segment segment{};
    segment.points = {{0, 0}, {1, 0}};
    segment.colors = {0xff123456};
    TrackSlopeDisplay::TrackSlopes slopes;
    slopes.segments = {{0.05}};
    const QVariantMap appearance{{"coloring", "slope"}};

    const auto missing = TrackRenderAppearance::apply({segment}, appearance, {}, nullptr);
    const auto mismatched = TrackRenderAppearance::apply({segment}, appearance, {}, &slopes);
    QCOMPARE(missing.first().colors, (QList<quint32>{0xff123456}));
    QCOMPARE(mismatched.first().colors, (QList<quint32>{0xff123456}));
    QVERIFY(TrackRenderAppearance::apply({}, appearance, {}, &slopes).isEmpty());
}

void TrackRenderAppearanceTest::colorsSpeedWallsPerSegment()
{
    Tracks::Segment first{};
    first.points = {{0, 0}, {1, 0}, {2, 0}};
    first.speeds = {0, std::numeric_limits<double>::quiet_NaN(), 10};
    Tracks::Segment second{};
    second.points = {{3, 0}, {4, 0}};
    second.speeds = {20, 20};

    const auto rendered = TrackRenderAppearance::apply(
        {first, second}, {{"wallColor", "speed"}}, {}, nullptr);
    QCOMPARE(rendered.size(), 2);
    QCOMPARE(rendered.at(0).wallColors, (QList<quint32>{0xff2ee62e, 0xffe6e62e, 0xffe62e2e}));
    QCOMPARE(rendered.at(1).wallColors, (QList<quint32>{0xffe6e62e, 0xffe6e62e}));
    QVERIFY(rendered.at(0).start);
    QVERIFY(!rendered.at(0).finish);
    QVERIFY(!rendered.at(1).start);
    QVERIFY(rendered.at(1).finish);
}

void TrackRenderAppearanceTest::colorsSlopeWallsAcrossRepeatedPoints()
{
    Tracks::Segment segment{};
    segment.points = {{0, 0}, {0, 0}, {1, 0}, {2, 0}};
    segment.elevations = {0, 10, 20, 10};
    const auto rendered = TrackRenderAppearance::apply(
        {segment}, {{"wallColor", "slope"}}, {}, nullptr);
    QCOMPARE(rendered.size(), 1);
    QCOMPARE(rendered.first().wallColors,
             (QList<quint32>{0xffe6e62e, 0xffe6e62e, 0xffe62e2e, 0xff2ee62e}));
    QCOMPARE(rendered.first().points, segment.points);
    QVERIFY(segment.wallColors.isEmpty());
}

QTEST_APPLESS_MAIN(TrackRenderAppearanceTest)
#include "TrackRenderAppearanceTest.moc"
