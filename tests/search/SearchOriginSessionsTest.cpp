#include "search/origin/SearchOriginSessions.h"

#include <QtTest>

#include <memory>

class SearchOriginSessionsTest : public QObject
{
    Q_OBJECT
private slots:
    void nestedOwnersAndFallback();
    void ownerOutlivesSessions();
};

void SearchOriginSessionsTest::nestedOwnersAndFallback()
{
    using Origin = SearchOriginSessions::Origin;
    QPointF center(1, 2);
    QList<QPair<Origin, Origin>> changes;
    SearchOriginSessions sessions([&] { return center; },
        [&](const Origin &before, const Origin &after) { changes.append({before, after}); });
    auto outer = std::make_unique<QObject>();
    auto inner = std::make_unique<QObject>();
    sessions.begin(nullptr, {9, 9}, false);
    sessions.begin(outer.get(), {3, 4}, false);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.last().first.point, center);
    QCOMPARE(changes.last().second.point, QPointF(3, 4));
    QVERIFY(!changes.last().second.mapCenter);
    sessions.begin(outer.get(), {8, 8}, true);
    sessions.begin(inner.get(), {5, 6}, true);
    sessions.update(outer.get(), {7, 8}, false);
    QCOMPARE(sessions.active().point, QPointF(5, 6));
    QCOMPARE(changes.size(), 2);
    outer.reset();
    QCOMPARE(changes.size(), 2);
    sessions.update(inner.get(), {5, 6}, true);
    QCOMPARE(changes.size(), 2);
    sessions.update(inner.get(), {7, 8}, false);
    QCOMPARE(changes.size(), 3);
    center = {10, 11};
    inner.reset();
    QCOMPARE(changes.size(), 4);
    QCOMPARE(changes.last().first.point, QPointF(7, 8));
    QCOMPARE(changes.last().second.point, center);
    QVERIFY(changes.last().second.mapCenter);
}

void SearchOriginSessionsTest::ownerOutlivesSessions()
{
    QObject owner;
    int calls = 0;
    {
        SearchOriginSessions sessions([] { return QPointF(); },
            [&](const auto &, const auto &) { ++calls; });
        sessions.begin(&owner, {1, 2}, false);
        QCOMPARE(calls, 1);
    }
    // The owner's later destruction must not call the destroyed session manager.
}

QTEST_GUILESS_MAIN(SearchOriginSessionsTest)
#include "SearchOriginSessionsTest.moc"
