#include <OsmAndCore/QtExtensions.h>

#include "SearchHistoryDeletionTest.h"
#include "SearchMapWindow.h"
#include "map/MapView.h"
#include "mapview/TestSupport.h"
#include "search/SearchHistory.h"

#include <QDir>
#include <QFile>
#include <QQuickItem>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

void SearchHistoryDeletionTest::deletesIdentityAcrossStoreObservers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto searchPath = directory.filePath(QStringLiteral("search.json"));
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    SearchHistory history(searchPath);
    SearchHistory navigation(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(history.record(QStringLiteral("Search"), {}, {13, 51}));
    QVERIFY(navigation.record(QStringLiteral("Duplicate"), {}, {14, 52}));
    QVERIFY(navigation.record(QStringLiteral("Duplicate"), {}, {15, 53}));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(fixture.window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(fixture.window->contentItem(), QStringLiteral("searchPage"))));
    auto *state = page->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(state);
    const auto rows = state->property("combined").toList();
    QVariantList selected;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const auto row = rows.at(i).toMap();
        if (!row.value(QStringLiteral("historyNavigation")).toBool()
            || row.value(QStringLiteral("placeLocation")).toPointF() == QPointF(14, 52))
            selected.append(int(i));
    }
    QCOMPARE(selected.size(), 2);
    bool inserted = false;
    int observedSearchCount = -1;
    QObject::connect(&history, &QAbstractItemModel::modelReset, page, [&] {
        observedSearchCount = history.count();
        inserted = navigation.record(QStringLiteral("Inserted"), {}, {16, 54});
    });
    QSignalSpy navigationResets(&navigation, &QAbstractItemModel::modelReset);
    QVERIFY(navigationResets.isValid());
    QVERIFY(QMetaObject::invokeMethod(state, "removeRows", Q_ARG(QVariant, QVariant::fromValue(selected))));
    QVERIFY(inserted);
    QCOMPARE(observedSearchCount, 0);
    QCOMPARE(navigationResets.size(), 2);
    const auto remaining = navigation.filteredHistory(nullptr, {});
    QCOMPARE(remaining.size(), 2);
    QCOMPARE(remaining.at(0).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Inserted"));
    QCOMPARE(remaining.at(1).toMap().value(QStringLiteral("placeLocation")).toPointF(), QPointF(15, 53));
    SearchHistory reopenedSearch(searchPath);
    SearchHistory reopenedNavigation(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopenedSearch.count(), 0);
    const auto saved = reopenedNavigation.filteredHistory(nullptr, {});
    QCOMPARE(saved.size(), 2);
    QCOMPARE(saved.at(0).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Inserted"));
    QCOMPARE(saved.at(1).toMap().value(QStringLiteral("placeLocation")).toPointF(), QPointF(15, 53));
}

void SearchHistoryDeletionTest::rejectsInvalidDeletionIdentities()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("search.json"));
    SearchHistory history(path);
    QVERIFY(history.record(QStringLiteral("First"), {}, {13, 51}));
    QVERIFY(history.record(QStringLiteral("Second"), {}, {14, 52}));
    const auto rows = history.filteredHistory(nullptr, {});
    const auto first = rows.at(0).toMap().value(QStringLiteral("historyEntryToken"));
    const auto second = rows.at(1).toMap().value(QStringLiteral("historyEntryToken"));
    QSignalSpy resets(&history, &QAbstractItemModel::modelReset);
    QVERIFY(resets.isValid());
    QVERIFY(!history.removeSelectedTokens({}));
    QVERIFY(!history.removeSelectedTokens({first, first}));
    QVERIFY(!history.removeSelectedTokens({first, QStringLiteral("missing")}));
    QCOMPARE(resets.size(), 0);
    QCOMPARE(history.count(), 2);
    QVERIFY(history.removeSelectedTokens({first}));
    QVERIFY(!history.removeSelectedTokens({first, second}));
    QCOMPARE(resets.size(), 1);
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.filteredHistory(nullptr, {}).first().toMap().value(QStringLiteral("historyEntryToken")), second);
    SearchHistory reopened(path);
    QCOMPARE(reopened.count(), 1);
    QCOMPARE(reopened.filteredHistory(nullptr, {}).first().toMap().value(QStringLiteral("placeTitle")).toString(),
             rows.at(1).toMap().value(QStringLiteral("placeTitle")).toString());
}

void SearchHistoryDeletionTest::rejectsIdentityRemovedByObserver()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    SearchHistory history(directory.filePath(QStringLiteral("search.json")));
    SearchHistory navigation(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(history.record(QStringLiteral("Search"), {}, {13, 51}));
    QVERIFY(navigation.record(QStringLiteral("Selected"), {}, {14, 52}));
    QVERIFY(navigation.record(QStringLiteral("Kept"), {}, {15, 53}));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(fixture.window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(fixture.window->contentItem(), QStringLiteral("searchPage"))));
    auto *state = page->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(state);
    const auto rows = state->property("combined").toList();
    QVariantList selected;
    QVariant selectedToken;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const auto row = rows.at(i).toMap();
        if (!row.value(QStringLiteral("historyNavigation")).toBool()
            || row.value(QStringLiteral("placeTitle")).toString() == QLatin1String("Selected")) {
            selected.append(int(i));
            if (row.value(QStringLiteral("historyNavigation")).toBool())
                selectedToken = row.value(QStringLiteral("historyEntryToken"));
        }
    }
    QCOMPARE(selected.size(), 2);
    QVERIFY(selectedToken.isValid());
    bool removed = false;
    QObject::connect(&history, &QAbstractItemModel::modelReset, page, [&] {
        removed = navigation.removeSelectedTokens({selectedToken});
    });
    QSignalSpy resets(&navigation, &QAbstractItemModel::modelReset);
    QVERIFY(resets.isValid());
    QVERIFY(QMetaObject::invokeMethod(state, "removeRows", Q_ARG(QVariant, QVariant::fromValue(selected))));
    QVERIFY(removed);
    QCOMPARE(resets.size(), 1);
    QCOMPARE(navigation.count(), 1);
    QCOMPARE(navigation.filteredHistory(nullptr, {}).first().toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Kept"));
    SearchHistory reopened(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 1);
    QCOMPARE(reopened.filteredHistory(nullptr, {}).first().toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Kept"));
}

void SearchHistoryDeletionTest::attemptsSecondStoreAfterSaveFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto searchPath = directory.filePath(QStringLiteral("search.json"));
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    SearchHistory history(searchPath);
    SearchHistory navigation(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(history.record(QStringLiteral("Search place"), {}, {13, 51}));
    QVERIFY(navigation.record(QStringLiteral("Navigation place"), {}, {14, 52}));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(fixture.window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(fixture.window->contentItem(), QStringLiteral("searchPage"))));
    auto *state = page->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(state);
    QCOMPARE(state->property("combined").toList().size(), 2);
    QVERIFY(QFile::rename(searchPath, searchPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(searchPath));
    QSignalSpy searchResets(&history, &QAbstractItemModel::modelReset);
    QSignalSpy navigationResets(&navigation, &QAbstractItemModel::modelReset);
    QVERIFY(searchResets.isValid());
    QVERIFY(navigationResets.isValid());
    const QVariantList selected{0, 1};
    QVERIFY(QMetaObject::invokeMethod(state, "removeRows", Q_ARG(QVariant, QVariant::fromValue(selected))));
    QCOMPARE(history.count(), 1);
    QCOMPARE(navigation.count(), 0);
    QCOMPARE(searchResets.size(), 0);
    QCOMPARE(navigationResets.size(), 1);
    QVERIFY(!history.error().isEmpty());
    QVERIFY(QDir().rmdir(searchPath));
    QVERIFY(QFile::rename(searchPath + QStringLiteral(".saved"), searchPath));
    SearchHistory reopenedSearch(searchPath);
    SearchHistory reopenedNavigation(navigationPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopenedSearch.count(), 1);
    QCOMPARE(reopenedSearch.filteredHistory(nullptr, {}).first().toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Search place"));
    QCOMPARE(reopenedNavigation.count(), 0);
}
