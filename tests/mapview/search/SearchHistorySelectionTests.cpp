#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchMapWindow.h"
#include "map/MapView.h"
#include "mapview/TestSupport.h"
#include "search/SearchHistory.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QQuickItem>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

void StartupSearchScenariosTest::activatesHistoryAcrossSynchronousReset()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search.json")));
    QVERIFY(history.importBackup(QJsonArray{QJsonObject{
        {"latitude", 51.0}, {"longitude", 13.0}, {"pointDescription", "address#Selected address"},
        {"displayName", "Selected place"}, {"address", "Selected detail"},
        {"lastAccessedTime", QDateTime::currentMSecsSinceEpoch()}, {"source", "SEARCH"}}}));
    const auto selected = history.filteredHistory(nullptr, {}).first().toMap();
    QCOMPARE(selected.value(QStringLiteral("historyPointType")).toString(), QStringLiteral("address"));
    QCOMPARE(selected.value(QStringLiteral("historyAddressName")).toString(), QStringLiteral("Selected address"));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("searchPage"))));
    QQuickItem *entry = nullptr;
    QTRY_VERIFY((entry = sceneItem(page, QStringLiteral("searchHistoryEntry"))) && entry->isVisible());
    QSignalSpy chosen(page, SIGNAL(placeChosen(QPointF,QString,QString,bool,QVariant,bool,QString,bool,QVariant,bool,QString,int)));
    QVERIFY(chosen.isValid());
    int resets = 0;
    int choicesAtReset = -1;
    connect(&history, &QAbstractItemModel::modelReset, page, [&] {
        ++resets;
        choicesAtReset = chosen.size();
    });
    auto *state = page->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(state);
    QVERIFY(page->setProperty("selectingRoutePoint", true));
    QVERIFY(QMetaObject::invokeMethod(state, "accessEntry",
                                      Q_ARG(QVariant, false),
                                      Q_ARG(QVariant, selected.value(QStringLiteral("historyEntryToken")))));
    QCOMPARE(resets, 0);
    QVERIFY(page->setProperty("selectingRoutePoint", false));
    QVERIFY(QMetaObject::invokeMethod(entry, "clicked"));
    QCOMPARE(resets, 1);
    QCOMPARE(choicesAtReset, 0);
    QCOMPARE(chosen.size(), 1);
    const auto args = chosen.takeFirst();
    QCOMPARE(args.at(0).toPointF(), QPointF(13, 51));
    QCOMPARE(args.at(1).toString(), QStringLiteral("Selected place"));
    QCOMPARE(args.at(2).toString(), QStringLiteral("Selected detail"));
    QVERIFY(args.at(5).toBool());
    QCOMPARE(args.at(10).toString(), QStringLiteral("Selected address"));
    QCOMPARE(history.count(), 1);
    SearchHistory reopened(directory.filePath(QStringLiteral("search.json")));
    QCOMPARE(reopened.count(), 1);
}

void StartupSearchScenariosTest::revealsHistorySelectionKeyboardFocus()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search.json")));
    for (int i = 0; i < 6; ++i)
        QVERIFY(history.record(QStringLiteral("Trail %1").arg(i), QStringLiteral("Sample trailhead"),
                               QPointF(i * 0.001, i * 0.001)));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("searchPage"))));
    QQuickItem *select = nullptr;
    QTRY_VERIFY((select = sceneItem(page, QStringLiteral("selectSearchHistory"))) && select->isVisible());
    window->resize(320, 530);
    QVERIFY(QMetaObject::invokeMethod(select, "clicked"));
    auto *selectAll = sceneItem(page, QStringLiteral("selectAllSearchHistory"));
    QVERIFY(selectAll);
    selectAll->forceActiveFocus(Qt::TabFocusReason);

    auto verifyFocus = [&] {
        auto *focus = window->activeFocusItem();
        if (!focus || focus->objectName() != QLatin1String("selectSearchHistoryEntry"))
            return false;
        auto *row = focus->parentItem();
        while (row && row->objectName() != QLatin1String("searchHistoryEntry"))
            row = row->parentItem();
        if (!row)
            return false;
        const auto bounds = row->mapRectToScene(row->boundingRect());
        for (auto *parent = row->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip() &&
                !parent->mapRectToScene(parent->boundingRect()).adjusted(-1, -1, 1, 1).contains(bounds))
                return false;
        }
        return window->contentItem()->boundingRect().adjusted(-1, -1, 1, 1).contains(bounds);
    };
    int forward = 0;
    for (int i = 0; i < 20 && forward < 6; ++i) {
        QTest::keyClick(window, Qt::Key_Tab);
        QTest::qWait(120);
        if (window->activeFocusItem() &&
            window->activeFocusItem()->objectName() == QLatin1String("selectSearchHistoryEntry")) {
            QVERIFY2(verifyFocus(), "Forward-focused history row is clipped");
            ++forward;
        }
    }
    QCOMPARE(forward, 6);
    int reverse = 0;
    for (int i = 0; i < 5; ++i) {
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTest::qWait(120);
        QVERIFY2(verifyFocus(), "Reverse-focused history row is clipped");
        ++reverse;
    }
    QCOMPARE(reverse, 5);
    QCOMPARE(history.count(), 6);
}

void StartupSearchScenariosTest::cancelsAndDeletesMixedHistorySelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search.json")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QVERIFY(history.record(QStringLiteral("Search place"), {}, {13, 51}));
    QVERIFY(navigation.record(QStringLiteral("Navigation place"), {}, {14, 52}));
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("searchPage"))));
    QQuickItem *select = nullptr;
    auto *state = page->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(state);
    QTRY_VERIFY((select = sceneItem(page, QStringLiteral("selectSearchHistory"))) && select->isVisible());
    QVERIFY(QMetaObject::invokeMethod(select, "clicked"));
    auto *selectAll = sceneItem(page, QStringLiteral("selectAllSearchHistory"));
    QVERIFY(selectAll);
    QVERIFY(QMetaObject::invokeMethod(selectAll, "clicked"));
    QCOMPARE(state->property("selectedRows").toList().size(), 2);
    QVERIFY(state->setProperty("filter", QStringLiteral("Search")));
    QVERIFY(!state->property("selecting").toBool());
    QVERIFY(state->property("selectedRows").toList().isEmpty());
    QVERIFY(state->setProperty("filter", QString()));
    QVERIFY(QMetaObject::invokeMethod(select, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(selectAll, "clicked"));
    QVERIFY(state->setProperty("sortMode", 2));
    QVERIFY(!state->property("selecting").toBool());
    QVERIFY(state->property("selectedRows").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(select, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(selectAll, "clicked"));
    QVERIFY(state->setProperty("sourceFilter", 1));
    QVERIFY(!state->property("selecting").toBool());
    QVERIFY(state->property("selectedRows").toList().isEmpty());
    QVERIFY(state->setProperty("sourceFilter", 0));
    QVERIFY(QMetaObject::invokeMethod(select, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(selectAll, "clicked"));
    QCOMPARE(state->property("selectedRows").toList().size(), 2);
    int searchResets = 0;
    int navigationResets = 0;
    bool cancelledBeforeNavigationReset = false;
    connect(&history, &QAbstractItemModel::modelReset, page, [&] { ++searchResets; });
    connect(&navigation, &QAbstractItemModel::modelReset, page, [&] {
        ++navigationResets;
        cancelledBeforeNavigationReset = !state->property("selecting").toBool()
            && state->property("selectedRows").toList().isEmpty();
    });
    auto *deleteButton = sceneItem(page, QStringLiteral("deleteSelectedSearchHistory"));
    QVERIFY(deleteButton && deleteButton->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(deleteButton, "clicked"));
    QObject *dialog = nullptr;
    for (auto *child : page->findChildren<QObject *>()) {
        if (child->property("title").toString() == QStringLiteral("Delete selected history?")) {
            dialog = child;
            break;
        }
    }
    QVERIFY(dialog);
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QCOMPARE(searchResets, 1);
    QCOMPARE(navigationResets, 1);
    QVERIFY(cancelledBeforeNavigationReset);
    QCOMPARE(history.count(), 0);
    QCOMPARE(navigation.count(), 0);
    SearchHistory reopenedSearch(directory.filePath(QStringLiteral("search.json")));
    SearchHistory reopenedNavigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    QCOMPARE(reopenedSearch.count(), 0);
    QCOMPARE(reopenedNavigation.count(), 0);
}
