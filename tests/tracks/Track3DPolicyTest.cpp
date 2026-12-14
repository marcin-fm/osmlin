#include "map/Track3DPolicy.h"
#include <QtTest>
#include <limits>

class Track3DPolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void heightsUseSelectedValues();
    void wallMappingPriority();
    void wallAlphaAndLineVisibility();
};

void Track3DPolicyTest::heightsUseSelectedValues()
{
    Tracks::Segment track{};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    track.speeds = {1.5, nan, inf, -2};
    track.elevations = {42, -4};
    track.sensorValues.insert(QStringLiteral("heart_rate"), {72, inf, 81});
    track.visualization = QStringLiteral("speed");
    QCOMPARE(Track3DPolicy::heights(track, 5), (QList<float>{15, 0, 0, -20, 0}));
    track.visualization = QStringLiteral("altitude");
    QCOMPARE(Track3DPolicy::heights(track, 3), (QList<float>{42, -4, 0}));
    track.visualization = QStringLiteral("heart_rate");
    QCOMPARE(Track3DPolicy::heights(track, 4), (QList<float>{72, 0, 81, 0}));
    track.visualization = QStringLiteral("unknown");
    QCOMPARE(Track3DPolicy::heights(track, 2), (QList<float>{0, 0}));
    track.visualization = QStringLiteral("fixed_height");
    track.fixedHeight = 17.5;
    QCOMPARE(Track3DPolicy::heights(track, 2), (QList<float>{17.5f, 17.5f}));
    track.fixedHeight = inf;
    QVERIFY(std::isinf(Track3DPolicy::heights(track, 1).first()));
}

void Track3DPolicyTest::wallMappingPriority()
{
    using Track3DPolicy::WallMapping;
    Tracks::Segment track{};
    track.wallColor = QStringLiteral("upward_gradient");
    track.wallColors = {1, 2};
    QCOMPARE(Track3DPolicy::wallMapping(track, 2, 2), WallMapping::Wall);
    track.wallColors = {1};
    QCOMPARE(Track3DPolicy::wallMapping(track, 2, 2), WallMapping::Line);
    track.wallColor = QStringLiteral("downward_gradient");
    QCOMPARE(Track3DPolicy::wallMapping(track, 2, 2), WallMapping::Line);
    QCOMPARE(Track3DPolicy::wallMapping(track, 1, 2), WallMapping::None);
    track.wallColor = QStringLiteral("solid");
    QCOMPARE(Track3DPolicy::wallMapping(track, 2, 2), WallMapping::None);
    track.wallColors = {1, 2};
    QCOMPARE(Track3DPolicy::wallMapping(track, 2, 2), WallMapping::Wall);
    track.wallColors.clear();
    QCOMPARE(Track3DPolicy::wallMapping(track, 0, 0), WallMapping::Wall);
}

void Track3DPolicyTest::wallAlphaAndLineVisibility()
{
    QCOMPARE(Track3DPolicy::nearAlpha("none", .4f), 0.f);
    QCOMPARE(Track3DPolicy::farAlpha("none", .4f), 0.f);
    QCOMPARE(Track3DPolicy::nearAlpha("upward_gradient", .4f), 0.f);
    QCOMPARE(Track3DPolicy::farAlpha("upward_gradient", .4f), .4f);
    QCOMPARE(Track3DPolicy::nearAlpha("downward_gradient", .4f), .4f);
    QCOMPARE(Track3DPolicy::farAlpha("downward_gradient", .4f), 0.f);
    QCOMPARE(Track3DPolicy::nearAlpha("solid", .4f), .4f);
    QCOMPARE(Track3DPolicy::farAlpha("solid", .4f), .4f);
    QVERIFY(Track3DPolicy::showElevated("top"));
    QVERIFY(!Track3DPolicy::showSurface("top"));
    QVERIFY(!Track3DPolicy::showElevated("bottom"));
    QVERIFY(Track3DPolicy::showSurface("bottom"));
    QVERIFY(Track3DPolicy::showElevated("top_bottom"));
    QVERIFY(Track3DPolicy::showSurface("top_bottom"));
    QVERIFY(Track3DPolicy::showElevated("unknown"));
    QVERIFY(Track3DPolicy::showSurface("unknown"));
}

QTEST_APPLESS_MAIN(Track3DPolicyTest)
#include "Track3DPolicyTest.moc"
