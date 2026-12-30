#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "lifecycle/SearchReplacementTest.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "search/lifecycle/SearchLifecycle.h"

#include <QDeadlineTimer>
#include <QEvent>
#include <QPromise>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>
#include <QtConcurrentRun>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <atomic>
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

void SearchReplacementTest::coordinateResetKeepsReplacementBusyUntilCompletion()
{
    QStringList events;
    bool replaced = false;
    MapSearch search;
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QObject::connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
        events << QStringLiteral("reset:%1").arg(search.rowCount());
        if (!replaced) {
            replaced = true;
            search.setQuery(QStringLiteral("unmatched replacement fixture"));
        }
    });
    QObject::connect(&search, &MapSearch::busyChanged, &search, [&] {
        events << (search.busy() ? QStringLiteral("busy:true") : QStringLiteral("busy:false"));
    });
    search.setQuery(QStringLiteral("0, 0"));
    QCOMPARE(events, (QStringList{"reset:1", "reset:0", "busy:true"}));
    QCOMPARE(search.query(), QStringLiteral("unmatched replacement fixture"));
    QCOMPARE(search.rowCount(), 0);
    QVERIFY(search.busy());
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
}

void SearchReplacementTest::busyObserverReplacesQueuedSearchWithCoordinates()
{
    QStringList events;
    QStringList notifications;
    bool recording = false;
    MapSearch search;
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QObject::connect(&search, &MapSearch::searchRadiusChanged, &search, [&] {
        if (recording)
            notifications << QStringLiteral("radius");
    });
    QObject::connect(&search, &MapSearch::busyChanged, &search, [&] {
        recording = true;
        notifications << (search.busy() ? QStringLiteral("busy:true") : QStringLiteral("busy:false"));
        events << (search.busy() ? QStringLiteral("busy:true") : QStringLiteral("busy:false"));
        if (search.busy())
            search.setQuery(QStringLiteral("0, 0"));
    });
    QObject::connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
        events << QStringLiteral("reset:%1").arg(search.rowCount());
    });
    search.setQuery(QStringLiteral("unmatched initial fixture"));
    QCOMPARE(events, (QStringList{"busy:true", "reset:1", "busy:false"}));
    QCOMPARE(notifications, (QStringList{"busy:true", "radius", "busy:false", "radius", "radius"}));
    QCOMPARE(search.query(), QStringLiteral("0, 0"));
    QCOMPARE(search.rowCount(), 1);
    QVERIFY(!search.busy());
    QTest::qWait(350);
    QCOMPARE(search.rowCount(), 1);
    QVERIFY(!search.busy());
}

void StartupSearchScenariosTest::discardsSearchResultsFromReplacedCollection()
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
    search.m_lifecycle->m_controller = oldController;
    search.m_lifecycle->m_worker.setFuture(oldWorker.future());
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
    originSearch.m_lifecycle->m_debounce.stop();
    originSearch.m_lifecycle->m_queued = false;
    const auto originController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> originWorker;
    originWorker.start();
    originSearch.m_lifecycle->m_controller = originController;
    originSearch.m_lifecycle->m_runningOrigin = originSearch.searchOrigin();
    originSearch.m_lifecycle->m_worker.setFuture(originWorker.future());
    const auto publishedOldOrigin = observePublishedTitle(originSearch, staleTitle);
    originSearch.searchAround(&owner, newOrigin, false);
    QVERIFY(originController->isAborted());
    QVERIFY(originSearch.m_lifecycle->m_queued);
    originSearch.m_lifecycle->m_debounce.stop();
    originSearch.m_lifecycle->start();
    QVERIFY(originSearch.m_lifecycle->m_controller == originController);
    originWorker.addResult(QList<MapSearch::Result>{{staleTitle, {}, {0, 0}, 0, true}});
    originWorker.finish();
    QTRY_VERIFY(!originSearch.busy());
    QVERIFY(!*publishedOldOrigin);
    QCOMPARE(originSearch.rowCount(), 0);
    QCOMPARE(originSearch.resultOrigin(), newOrigin);
    QVERIFY(!originSearch.resultUsesMapCenter());
}

void StartupSearchScenariosTest::keepsReplacementSearchBusyWhenCollectionChangesDuringReset()
{
    bool replaced = false;
    MapSearch search;
    search.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
    search.setQuery(QStringLiteral("initial query"));
    search.m_lifecycle->m_debounce.stop();
    search.m_lifecycle->m_queued = false;
    search.m_lifecycle->m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> pending;
    pending.start();
    search.m_lifecycle->m_worker.setFuture(pending.future());
    connect(&search, &QAbstractItemModel::modelReset, &search, [&] {
        if (!replaced) {
            replaced = true;
            search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
        }
    });
    QSignalSpy finished(&search.m_lifecycle->m_worker, &QFutureWatcherBase::finished);
    pending.addResult({MapSearch::Result{QStringLiteral("old result"), {}, {0, 0}, 0, true}});
    pending.finish();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(replaced);
    QVERIFY(search.busy());
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
}

void SearchReplacementTest::debouncesQueryQueuedDuringReset()
{
    bool replacedQuery = false;
    MapSearch queued;
    queued.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    queued.setQuery(QStringLiteral("0, 0"));
    connect(&queued, &QAbstractItemModel::modelReset, &queued, [&] {
        if (!replacedQuery) {
            replacedQuery = true;
            queued.setQuery(QStringLiteral("replacement debounce query"));
        }
    });
    queued.setQuery(QStringLiteral("initial debounce query"));
    QVERIFY(replacedQuery);
    QCOMPARE(queued.query(), QStringLiteral("replacement debounce query"));
    QVERIFY(queued.busy());
    QVERIFY(queued.m_lifecycle->m_queued);
    QVERIFY(queued.m_lifecycle->m_debounce.isActive());
    QTRY_VERIFY(!queued.busy());
    QCOMPARE(queued.rowCount(), 0);
}

void SearchReplacementTest::debouncesQueryQueuedFromCompletion()
{
    bool queuedFromCompletion = false;
    // Completion's busyChanged observer can queue a new search synchronously.
    // The old completion must not start that replacement before its debounce.
    MapSearch completion;
    completion.m_collection = std::make_shared<OsmAnd::ObfsCollection>();
    completion.setQuery(QStringLiteral("initial completion query"));
    completion.m_lifecycle->m_debounce.stop();
    completion.m_lifecycle->m_queued = false;
    completion.m_lifecycle->m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<MapSearch::Result>> worker;
    worker.start();
    completion.m_lifecycle->m_worker.setFuture(worker.future());
    connect(&completion, &MapSearch::busyChanged, &completion, [&] {
        if (!completion.busy() && !queuedFromCompletion) {
            queuedFromCompletion = true;
            completion.setQuery(QStringLiteral("replacement completion query"));
        }
    });
    worker.addResult(QList<MapSearch::Result>{});
    worker.finish();
    QTRY_VERIFY(queuedFromCompletion);
    QVERIFY(completion.busy());
    QVERIFY(completion.m_lifecycle->m_queued);
    QVERIFY(completion.m_lifecycle->m_debounce.isActive());
    QTRY_VERIFY(!completion.busy());
}

void StartupSearchScenariosTest::defersSearchOwnerDestructionAfterNotification_data()
{
    QTest::addColumn<bool>("busyNotification");
    QTest::newRow("model-reset") << false;
    QTest::newRow("busy") << true;
}

void StartupSearchScenariosTest::defersSearchOwnerDestructionAfterNotification()
{
    QFETCH(bool, busyNotification);
    auto owner = std::make_unique<MapView>();
    auto *search = owner->search();
    search->setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QPointer<MapView> guard(owner.get());
    QObject observer;
    int publications = 0;
    bool requestedDeletion = false;
    const auto requestDeletion = [&] {
        ++publications;
        if (!requestedDeletion) {
            requestedDeletion = true;
            owner->deleteLater();
        }
    };
    if (busyNotification)
        connect(search, &MapSearch::busyChanged, &observer, requestDeletion, Qt::DirectConnection);
    else
        connect(search, &QAbstractItemModel::modelReset, &observer, requestDeletion, Qt::DirectConnection);

    search->setQuery(busyNotification ? QStringLiteral("unmatched deferred deletion")
                                      : QStringLiteral("0, 0"));
    QVERIFY(requestedDeletion);
    QVERIFY(guard);
    const int beforeDeletion = publications;
    owner.release(); // The deferred-delete event now owns the destruction.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(guard.isNull());
    QTest::qWait(350);
    QCOMPARE(publications, beforeDeletion);
}

void StartupSearchScenariosTest::abortsSearchWorkerWhenOwnerIsDestroyed()
{
    auto owner = std::make_unique<MapView>();
    auto *search = owner->search();
    auto controller = std::make_shared<OsmAnd::SimpleQueryController>();
    auto started = std::make_shared<QSemaphore>();
    auto observedAbort = std::make_shared<std::atomic<bool>>(false);
    search->m_lifecycle->m_controller = controller;
    search->m_lifecycle->m_worker.setFuture(QtConcurrent::run([controller, started, observedAbort] {
        started->release();
        QDeadlineTimer deadline(3000);
        while (!controller->isAborted() && !deadline.hasExpired())
            QThread::msleep(1);
        observedAbort->store(controller->isAborted());
        return QList<MapSearch::Result>{{QStringLiteral("must not publish"), {}, {0, 0}, 0, true}};
    }));
    QObject observer;
    int resets = 0;
    int completions = 0;
    connect(search, &QAbstractItemModel::modelReset, &observer, [&] { ++resets; });
    connect(&search->m_lifecycle->m_worker, &QFutureWatcherBase::finished, &observer, [&] { ++completions; });
    const bool workerStarted = started->tryAcquire(1, 2000);
    QPointer<MapView> guard(owner.get());
    owner.reset();
    QVERIFY(workerStarted);
    QVERIFY(guard.isNull());
    QVERIFY(controller->isAborted());
    QVERIFY(observedAbort->load());
    QCoreApplication::processEvents();
    QCOMPARE(resets, 0);
    QCOMPARE(completions, 0);
}

void StartupSearchScenariosTest::cancelsSearchDebounceWhenOwnerIsDestroyed()
{
    auto owner = std::make_unique<MapView>();
    auto *search = owner->search();
    search->setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    search->setQuery(QStringLiteral("unmatched pending debounce"));
    QVERIFY(search->busy());
    QVERIFY(search->m_lifecycle->m_queued);
    QVERIFY(search->m_lifecycle->m_debounce.isActive());
    QObject observer;
    int publications = 0;
    connect(search, &MapSearch::busyChanged, &observer, [&] { ++publications; });
    connect(search, &QAbstractItemModel::modelReset, &observer, [&] { ++publications; });
    QPointer<MapView> guard(owner.get());
    owner.reset();
    QVERIFY(guard.isNull());
    QTest::qWait(350);
    QCOMPARE(publications, 0);
}
