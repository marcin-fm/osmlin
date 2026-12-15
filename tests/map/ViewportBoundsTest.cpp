#include "map/viewport/ViewportBounds.h"

#include <QtTest>

#include <array>

class ViewportBoundsTest : public QObject
{
    Q_OBJECT
private slots:
    void calculatesBounds_data();
    void calculatesBounds();
    void stopsOnFailedProjection();
    void respectsRoundedMinimumZoom();
    void fitsMapOpenRectangle();
    void fitsRotationSafeBounds();
};

void ViewportBoundsTest::calculatesBounds_data()
{
    QTest::addColumn<QPointF>("center");
    QTest::addColumn<QPointF>("first");
    QTest::addColumn<QPointF>("second");
    QTest::addColumn<QPointF>("third");
    QTest::addColumn<QPointF>("fourth");
    QTest::addColumn<QGeoRectangle>("expected");

    QTest::newRow("ordinary") << QPointF(10, 20)
        << QPointF(8, 24) << QPointF(13, 23) << QPointF(9, 17) << QPointF(12, 16)
        << QGeoRectangle(QGeoCoordinate(24, 8), QGeoCoordinate(16, 13));
    QTest::newRow("east-across-dateline") << QPointF(179, 0)
        << QPointF(178, 2) << QPointF(-179, 2) << QPointF(178, -2) << QPointF(-179, -2)
        << QGeoRectangle(QGeoCoordinate(2, 178), QGeoCoordinate(-2, -179));
    QTest::newRow("west-across-dateline") << QPointF(-179, 0)
        << QPointF(179, 2) << QPointF(-178, 2) << QPointF(179, -2) << QPointF(-178, -2)
        << QGeoRectangle(QGeoCoordinate(2, 179), QGeoCoordinate(-2, -178));
    QTest::newRow("center-outside-corners") << QPointF(10, 20)
        << QPointF(12, 24) << QPointF(13, 23) << QPointF(12, 22) << QPointF(13, 21)
        << QGeoRectangle(QGeoCoordinate(24, 10), QGeoCoordinate(20, 13));
    QTest::newRow("half-turn-remainder-ties-to-even") << QPointF(0, 0)
        << QPointF(180, 1) << QPointF(-180, 1) << QPointF(180, -1) << QPointF(-180, -1)
        << QGeoRectangle(QGeoCoordinate(1, -180), QGeoCoordinate(-1, 180));
}

void ViewportBoundsTest::calculatesBounds()
{
    QFETCH(QPointF, center);
    QFETCH(QPointF, first);
    QFETCH(QPointF, second);
    QFETCH(QPointF, third);
    QFETCH(QPointF, fourth);
    QFETCH(QGeoRectangle, expected);
    const std::array<QPointF, 4> points{first, second, third, fourth};
    const std::array<QPoint, 4> corners{QPoint(0, 0), QPoint(99, 0), QPoint(0, 49), QPoint(99, 49)};
    int calls = 0;
    bool orderCorrect = true;
    const auto bounds = ViewportBounds::calculate(center, 10, 10, QSize(100, 50),
        [&](const QPoint &corner, QPointF &point) {
            if (calls >= 4)
                return false;
            orderCorrect = orderCorrect && corner == corners[calls];
            point = points[calls++];
            return true;
        });
    QCOMPARE(calls, 4);
    QVERIFY(orderCorrect);
    QCOMPARE(bounds, expected);
}

void ViewportBoundsTest::stopsOnFailedProjection()
{
    for (int failure = 0; failure < 4; ++failure) {
        int calls = 0;
        const auto bounds = ViewportBounds::calculate(QPointF(10, 20), 10, 10, QSize(100, 50),
            [&](const QPoint &, QPointF &point) {
                point = QPointF(11, 21);
                return calls++ != failure;
            });
        QCOMPARE(calls, failure + 1);
        QVERIFY(!bounds.isValid());
    }
}

void ViewportBoundsTest::respectsRoundedMinimumZoom()
{
    int calls = 0;
    const auto project = [&](const QPoint &, QPointF &point) {
        ++calls;
        point = QPointF(11, 21);
        return true;
    };
    QVERIFY(!ViewportBounds::calculate(QPointF(10, 20), 9.49f, 10, QSize(100, 50), project).isValid());
    QCOMPARE(calls, 0);
    QVERIFY(ViewportBounds::calculate(QPointF(10, 20), 9.5f, 10, QSize(100, 50), project).isValid());
    QCOMPARE(calls, 4);
}

void ViewportBoundsTest::fitsMapOpenRectangle()
{
    const QSize size(1000, 1000);
    const auto fit = [&](int span, int tile, int minimum, int detail, int maximum) {
        return ViewportBounds::mapOpenZoom(0, 0, span, span, size, tile, minimum, detail, maximum);
    };
    QVERIFY(std::abs(fit(80000, 256, 2, 2, 16) - 16.0) < 1e-10);
    QVERIFY(std::abs(fit(80000, 384, 2, 2, 16) - 15.771181309504119) < 1e-10);
    QVERIFY(std::abs(fit(160000, qRound(256 * 1.254), 2, 2, 16) - 15.029714323102972) < 1e-10);
    QVERIFY(std::abs(fit(819199, 256, 2, 15, 16) - 15.0) < 1e-10);
    QVERIFY(std::abs(fit(819200, 256, 2, 15, 16) - 15.0) < 1e-10);
    QVERIFY(std::abs(fit(819201, 256, 2, 15, 16) - 12.99999823889873) < 1e-10);
    QCOMPARE(ViewportBounds::mapOpenZoom(0, 0, 262144, 262144, QSize(320, 400),
                                        256, 2, 14, 16), 14.0);
    QCOMPARE(ViewportBounds::mapOpenZoom(0, 0, 262144, 262144, QSize(320, 400),
                                        256, 2, 2, 16), 13.0);
    QCOMPARE(fit(0, 256, 2, 2, 30), 16.0);
    QCOMPARE(ViewportBounds::mapOpenZoom(-2147483647, 0, 1, 1, size, 256, 2, 2, 16), 2.0);
    QCOMPARE(fit(819200, 256, 2, 15, 10), 10.0);
}

void ViewportBoundsTest::fitsRotationSafeBounds()
{
    QCOMPARE(ViewportBounds::rotationSafeZoom(0.032958984375, 0, 262144, QSize(400, 500), 256), 13.0);
    QCOMPARE(ViewportBounds::rotationSafeZoom(0.032958984375, 0, 262144, QSizeF(500, 400.5), 256),
             13.0 + std::log2(400.5 / 400.0));
    QVERIFY(std::abs(ViewportBounds::rotationSafeZoom(1, 100, 200, QSize(1000, 1200), 256)
                     - 10.135709285901683) < 1e-10);
    QVERIFY(std::abs(ViewportBounds::rotationSafeZoom(1, 100, 200, QSize(500, 1200), 256)
                     - 9.135709285901683) < 1e-10);
    QCOMPARE(ViewportBounds::rotationSafeZoom(0, 100, 100, QSize(1000, 1000), 256), 17.0);
    QCOMPARE(ViewportBounds::rotationSafeZoom(360, 0, 2147483647, QSize(1000, 1000), 256), 2.0);
}

QTEST_APPLESS_MAIN(ViewportBoundsTest)
#include "ViewportBoundsTest.moc"
