#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "search/MapSearch.h"

#include <QPromise>
#include <QSignalSpy>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <memory>

namespace {
// The connection retains the observation state until the search is destroyed,
// including when an assertion returns from the test early.
std::shared_ptr<bool> observePublishedTitle(MapSearch &search, const QString &title)
{
    const auto published = std::make_shared<bool>(false);
    const int titleRole = search.roleNames().key("placeTitle");
    QObject::connect(&search, &QAbstractItemModel::modelReset, &search,
                     [&search, title, titleRole, published] {
        for (int row = 0; row < search.rowCount(); ++row) {
            if (search.data(search.index(row), titleRole).toString() == title)
                *published = true;
        }
    });
    return published;
}

}

void MapViewTest::discardsSearchResultsFromReplacedCollection()
{
    MapSearch search;
    search.setQuery(QStringLiteral("unmatched collection fixture"));
    const auto staleTitle = QStringLiteral("Stale worker result");
    const auto publishedStaleResult = observePublishedTitle(search, staleTitle);

    // Let the old worker finish only after replacing the collection, so
    // its completion runs while the replacement query is queued.
    search.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
    const auto oldController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> oldWorker;
    oldWorker.start();
    search.m_controller = oldController;
    search.m_worker.setFuture(oldWorker.future());
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    oldWorker.addResult(QList<MapSearch::Result>{{staleTitle, {}, {0, 0}, 0, true}});
    oldWorker.finish();

    QVERIFY(oldController->isAborted());
    QVERIFY(search.busy());
    QTRY_VERIFY(!search.busy());
    QVERIFY(!*publishedStaleResult);
    QCOMPARE(search.rowCount(), 0);

    // A changed origin also cancels the worker and queues a replacement.
    QObject owner;
    MapSearch originSearch;
    const QPointF oldOrigin(1, 2);
    const QPointF newOrigin(3, 4);
    originSearch.beginOriginSession(&owner, oldOrigin, true);
    originSearch.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    originSearch.setQuery(QStringLiteral("unmatched origin fixture"));
    originSearch.m_debounce.stop();
    originSearch.m_queued = false;
    const auto originController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> originWorker;
    originWorker.start();
    originSearch.m_controller = originController;
    originSearch.m_runningOrigin = originSearch.searchOrigin();
    originSearch.m_worker.setFuture(originWorker.future());
    const auto publishedOldOrigin = observePublishedTitle(originSearch, staleTitle);
    originSearch.searchAround(&owner, newOrigin, false);
    QVERIFY(originController->isAborted());
    QVERIFY(originSearch.m_queued);
    originSearch.m_debounce.stop();
    originSearch.startSearch();
    QVERIFY(originSearch.m_controller == originController);
    originWorker.addResult(QList<MapSearch::Result>{{staleTitle, {}, {0, 0}, 0, true}});
    originWorker.finish();
    QTRY_VERIFY(!originSearch.busy());
    QVERIFY(!*publishedOldOrigin);
    QCOMPARE(originSearch.rowCount(), 0);
    QCOMPARE(originSearch.resultOrigin(), newOrigin);
    QVERIFY(!originSearch.resultUsesMapCenter());
}

void MapViewTest::keepsReplacementSearchBusyWhenCollectionChangesDuringReset()
{
    bool replaced = false;
    MapSearch search;
    search.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
    search.setQuery(QStringLiteral("initial query"));
    search.m_debounce.stop();
    search.m_queued = false;
    search.m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> pending;
    pending.start();
    search.m_worker.setFuture(pending.future());
    connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
        if (!replaced) {
            replaced = true;
            search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
        }
    });
    QSignalSpy finished(&search.m_worker, &QFutureWatcherBase::finished);
    pending.addResult({MapSearch::Result{QStringLiteral("old result"), {}, {0, 0}, 0, true}});
    pending.finish();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(replaced);
    QVERIFY(search.busy());
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
}
