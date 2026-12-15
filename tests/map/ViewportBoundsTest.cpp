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

QTEST_APPLESS_MAIN(ViewportBoundsTest)
#include "ViewportBoundsTest.moc"
