#include "map/viewport/ViewportPublication.h"

#include <QtTest>

class ViewportPublicationTest : public QObject
{
    Q_OBJECT
private slots:
    void suppressesOnlyAnIdenticalPublishedState();
    void preservesFuzzyScaleAndDefaultInitialComparisons();
    void republishesWhenBoundsPolicyChanges();
    void carriesProjectedBoundsAndViewportValues();
};

void ViewportPublicationTest::suppressesOnlyAnIdenticalPublishedState()
{
    ViewportPublication::State state;
    int projections = 0;
    const auto project = [&](const QPoint &, QPointF &point) {
        ++projections;
        point = QPointF(11, 21);
        return true;
    };
    const auto first = state.update(QPointF(10, 20), 12, 30, 45, QSize(100, 50), 2.0, 10, project);
    QVERIFY(first);
    QCOMPARE(projections, 4);
    QVERIFY(!state.update(QPointF(10, 20), 12, 30, 45, QSize(100, 50), 2.0, 10, project));
    QCOMPARE(projections, 4);

    QVERIFY(state.update(QPointF(10, 20), 12, 30, 46, QSize(100, 50), 2.0, 10, project));
    QVERIFY(state.update(QPointF(10, 20), 12, 31, 46, QSize(100, 50), 2.0, 10, project));
    QVERIFY(state.update(QPointF(10, 20), 13, 31, 46, QSize(100, 50), 2.0, 10, project));
    QVERIFY(state.update(QPointF(10.1, 20), 13, 31, 46, QSize(100, 50), 2.0, 10, project));
    QVERIFY(state.update(QPointF(10.1, 20), 13, 31, 46, QSize(101, 50), 2.0, 10, project));
    QVERIFY(state.update(QPointF(10.1, 20), 13, 31, 46, QSize(101, 50), 2.1, 10, project));
}

void ViewportPublicationTest::preservesFuzzyScaleAndDefaultInitialComparisons()
{
    ViewportPublication::State state;
    int projections = 0;
    const auto project = [&](const QPoint &, QPointF &point) {
        ++projections;
        point = QPointF(11, 21);
        return true;
    };

    QVERIFY(!state.update(QPointF(), 0, 0, 90, QSize(), 0, std::numeric_limits<int>::max(), project));
    QCOMPARE(projections, 0);

    QVERIFY(state.update(QPointF(10, 20), 12.4, 30, 45, QSize(100, 50), 2.0, 10, project));
    QCOMPARE(projections, 4);
    QVERIFY(!state.update(QPointF(10, 20), 12.4, 30, 45, QSize(100, 50), 2.0 * (1.0 + 1e-15), 10,
                          project));
    QCOMPARE(projections, 4);
}

void ViewportPublicationTest::republishesWhenBoundsPolicyChanges()
{
    ViewportPublication::State state;
    int projections = 0;
    const auto project = [&](const QPoint &, QPointF &point) {
        ++projections;
        point = QPointF(11, 21);
        return true;
    };
    QVERIFY(state.update(QPointF(10, 20), 12, 30, 45, QSize(100, 50), 2.0, 10, project));
    QCOMPARE(projections, 4);
    const auto changed = state.update(QPointF(10, 20), 12.4, 30, 45, QSize(100, 50), 2.0, 13, project);
    QVERIFY(changed);
    QCOMPARE(projections, 4);
    QVERIFY(!changed->bounds.isValid());
    QVERIFY(!state.update(QPointF(10, 20), 12.4, 30, 45, QSize(100, 50), 2.0, 13, project));
    QCOMPARE(projections, 4);
    const auto crossedThreshold =
        state.update(QPointF(10, 20), 12.6, 30, 45, QSize(100, 50), 2.0, 13, project);
    QVERIFY(crossedThreshold);
    QVERIFY(crossedThreshold->bounds.isValid());
    QCOMPARE(projections, 8);
}

void ViewportPublicationTest::carriesProjectedBoundsAndViewportValues()
{
    ViewportPublication::State state;
    const auto publication = state.update(QPointF(10, 20), 12, 30, 45, QSize(100, 50), 2.0, 10,
        [](const QPoint &corner, QPointF &point) {
            point = corner.x() < 50 ? QPointF(8, 24) : QPointF(13, 16);
            return true;
        });
    QVERIFY(publication);
    QCOMPARE(publication->center, QPointF(10, 20));
    QCOMPARE(publication->zoom, 12.0f);
    QCOMPARE(publication->azimuth, 30.0f);
    QCOMPARE(publication->metersPerPixel, 2.0);
    QCOMPARE(publication->bounds,
             QGeoRectangle(QGeoCoordinate(24, 8), QGeoCoordinate(16, 13)));
}

QTEST_APPLESS_MAIN(ViewportPublicationTest)
#include "ViewportPublicationTest.moc"
