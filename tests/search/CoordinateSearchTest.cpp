#include "search/MapSearch.h"

#include <QLineF>
#include <QTest>

class CoordinateSearchTest : public QObject
{
    Q_OBJECT

private slots:
    void searchesCoordinates_data();
    void searchesCoordinates();
};

void CoordinateSearchTest::searchesCoordinates_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QPointF>("expected");
    QTest::addColumn<bool>("valid");
    QTest::newRow("origin") << QStringLiteral("0, 0") << QPointF(0, 0) << true;
    QTest::newRow("decimal") << QStringLiteral("12.34 -56.78") << QPointF(-56.78, 12.34) << true;
    QTest::newRow("decimal-commas") << QStringLiteral("(56,9500 24,1000)") << QPointF(24.1, 56.95) << true;
    QTest::newRow("hemisphere") << QStringLiteral("56° 57' N, 24° 6' E") << QPointF(24.1, 56.95) << true;
    QTest::newRow("geo-uri") << QStringLiteral("geo:56.95,24.1?z=17") << QPointF(24.1, 56.95) << true;
    QTest::newRow("longitude-limit") << QStringLiteral("56.95,181") << QPointF() << false;
    QTest::newRow("latitude-limit") << QStringLiteral("-91,24.1") << QPointF() << false;
    QTest::newRow("partial") << QStringLiteral("56.95") << QPointF() << false;
    QTest::newRow("address") << QStringLiteral("A-13") << QPointF() << false;
    QTest::newRow("invalid-plus-code") << QStringLiteral("QFVC9G8F+6XQ") << QPointF() << false;
}

void CoordinateSearchTest::searchesCoordinates()
{
    QFETCH(QString, query);
    QFETCH(QPointF, expected);
    QFETCH(bool, valid);
    MapSearch search;
    search.setQuery(query);
    QVERIFY(!search.busy());
    QCOMPARE(search.rowCount(), valid ? 1 : 0);
    if (valid) {
        const auto role = search.roleNames().key("placeLocation");
        QVERIFY(QLineF(search.data(search.index(0), role).toPointF(), expected).length() < 0.000001);
    }
}

QTEST_GUILESS_MAIN(CoordinateSearchTest)
#include "CoordinateSearchTest.moc"
