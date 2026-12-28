#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "NavigationAddressTest.h"
#include "search/SearchHistory.h"
#include "search/NavigationHistoryRecorder.h"
#include "routing/RoutePlanner.h"

#include <QDir>
#include <QJsonArray>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <utility>

void MapViewTest::preservesNamedTargetAfterEmptyLookup()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const auto path = directory.filePath("navigation.json");
    SearchHistory history(path, &settings, nullptr, SearchHistory::Source::Navigation);
    RoutePlanner planner;
    QList<NavigationHistoryRecorder::Completion> callbacks;
    NavigationHistoryRecorder recorder(&planner, &history,
        [&callbacks](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            callbacks.append(std::move(complete));
        });
    const QPointF point(24.1, 56.9);
    planner.beginTo(point, {});
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 0);
    planner.beginTo(point, {}, QStringLiteral("Selected favorite"));
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 1);
    callbacks.first()(QStringLiteral(""));
    SearchHistory reopened(path, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 1);
    const auto named = reopened.matching(QStringLiteral("Selected favorite"));
    QCOMPARE(named.size(), 1);
    QCOMPARE(named.first().toMap().value(QStringLiteral("location")).toPointF(), point);
    QCOMPARE(reopened.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#Selected favorite"));
}

void MapViewTest::defersNavigationHistoryAddress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    SearchHistory history(directory.filePath("navigation.json"), &settings, nullptr,
                          SearchHistory::Source::Navigation);
    RoutePlanner planner;
    QList<NavigationHistoryRecorder::Completion> callbacks;
    NavigationHistoryRecorder recorder(&planner, &history,
        [&callbacks](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            callbacks.append(std::move(callback));
        });
    const QPointF first(24.1, 56.9), second(24.2, 57.0);
    planner.beginTo(first, {});
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 0);
    planner.beginTo(second, {});
    QCOMPARE(callbacks.size(), 2);
    callbacks[0](QStringLiteral("Obsolete"));
    QCOMPARE(history.count(), 0);
    callbacks[1](QStringLiteral("Second"));
    QCOMPARE(history.count(), 1);
    callbacks[1](QStringLiteral("Repeated completion"));
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.data(history.index(0), Qt::UserRole + 1).toString(), QStringLiteral("Second"));

    planner.beginTo(first, {});
    planner.clear();
    planner.beginTo(first, {});
    QCOMPARE(callbacks.size(), 4);
    callbacks[2](QStringLiteral("Removed"));
    QCOMPARE(history.count(), 1);
    callbacks[3](QStringLiteral("First"));
    QCOMPARE(history.count(), 2);

    planner.beginTo(second, {});
    history.setEnabled(false);
    history.setEnabled(true);
    callbacks[4](QStringLiteral("Disabled"));
    QCOMPARE(history.count(), 2);
    planner.beginTo(second, {}, QStringLiteral("  Selected name  "));
    QCOMPARE(callbacks.size(), 5);
    QCOMPARE(history.matching(QStringLiteral("Selected name")).size(), 1);
    planner.beginTo(second, {});
    callbacks[5](QString());
    QCOMPARE(history.matching(QStringLiteral("57.00000, 24.20000")).size(), 1);
    planner.beginTo(first, {});
    QVERIFY(planner.quickActionPoint(second, 3));
    QCOMPARE(callbacks.size(), 8);
    planner.removeStop(0);
    callbacks[7](QStringLiteral("Removed stop"));
    QCOMPARE(history.count(), 4);
    callbacks[6](QStringLiteral("Retained destination"));
    QCOMPARE(history.count(), 5);
    SearchHistory reopened(directory.filePath("navigation.json"), &settings, nullptr,
                           SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 5);

    planner.beginTo(first, {});
    planner.beginTo(first, {}, QStringLiteral("Replacement name"));
    QCOMPARE(callbacks.size(), 9);
    callbacks[8](QStringLiteral("Superseded lookup"));
    QCOMPARE(history.matching(QStringLiteral("Replacement name")).size(), 1);
    QVERIFY(history.matching(QStringLiteral("Superseded lookup")).isEmpty());
    SearchHistory reopenedReplacement(directory.filePath("navigation.json"), &settings, nullptr,
                                      SearchHistory::Source::Navigation);
    const auto replacementMatches = reopenedReplacement.matching(QStringLiteral("Replacement name"));
    QCOMPARE(replacementMatches.size(), 1);
    QCOMPARE(replacementMatches.first().toMap().value(QStringLiteral("location")).toPointF(), first);
    QVERIFY(reopenedReplacement.matching(QStringLiteral("Superseded lookup")).isEmpty());

    NavigationHistoryRecorder::Completion afterDestruction;
    {
        RoutePlanner temporaryPlanner;
        NavigationHistoryRecorder temporaryRecorder(&temporaryPlanner, &history,
            [&afterDestruction](const QPointF &, NavigationHistoryRecorder::Completion callback) {
                afterDestruction = std::move(callback);
            });
        temporaryPlanner.beginTo(first, {});
    }
    QVERIFY(bool(afterDestruction));
    afterDestruction(QStringLiteral("Destroyed"));
    QVERIFY(history.matching(QStringLiteral("Destroyed")).isEmpty());

    NavigationHistoryRecorder::Completion afterPlannerDestruction;
    {
        auto temporaryPlanner = std::make_unique<RoutePlanner>();
        NavigationHistoryRecorder recorderOutlivingPlanner(temporaryPlanner.get(), &history,
            [&afterPlannerDestruction](const QPointF &, NavigationHistoryRecorder::Completion callback) {
                afterPlannerDestruction = std::move(callback);
            });
        temporaryPlanner->beginTo(first, {});
        temporaryPlanner.reset();
        QVERIFY(bool(afterPlannerDestruction));
        afterPlannerDestruction(QStringLiteral("Destroyed planner"));
        QVERIFY(history.matching(QStringLiteral("Destroyed planner")).isEmpty());
    }
}

void NavigationAddressTest::ignoresOldAddressAfterTargetReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const QPointF first(24.1, 56.9), second(24.2, 57.0);
    // Complete the replacement first, then deliver the old target's late lookup.
    SearchHistory changedHistory(directory.filePath("changed-target.json"), &settings, nullptr,
                                 SearchHistory::Source::Navigation);
    RoutePlanner changedPlanner;
    QList<NavigationHistoryRecorder::Completion> changedCallbacks;
    NavigationHistoryRecorder changedRecorder(&changedPlanner, &changedHistory,
        [&changedCallbacks](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            changedCallbacks.append(std::move(complete));
        });
    changedPlanner.beginTo(first, {});
    changedPlanner.beginTo(second, {});
    QCOMPARE(changedCallbacks.size(), 2);
    changedCallbacks[1](QStringLiteral("Current target address"));
    changedCallbacks[0](QStringLiteral("Stale target address"));
    const auto current = changedHistory.matching(QStringLiteral("Current target address"));
    QCOMPARE(current.size(), 1);
    QCOMPARE(current.first().toMap().value(QStringLiteral("location")).toPointF(), second);
    QVERIFY(changedHistory.matching(QStringLiteral("Stale target address")).isEmpty());
    SearchHistory reopenedChanged(directory.filePath("changed-target.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    const auto reopenedCurrent = reopenedChanged.matching(QStringLiteral("Current target address"));
    QCOMPARE(reopenedCurrent.size(), 1);
    QCOMPARE(reopenedCurrent.first().toMap().value(QStringLiteral("location")).toPointF(), second);
    QVERIFY(reopenedChanged.matching(QStringLiteral("Stale target address")).isEmpty());
}

void NavigationAddressTest::recordsAppliedDraftAddress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const QPointF first(24.1, 56.9), second(24.2, 57.0);
    SearchHistory history(directory.filePath("draft.json"), &settings, nullptr, SearchHistory::Source::Navigation);
    RoutePlanner draftPlanner;
    NavigationHistoryRecorder draftRecorder(&draftPlanner, &history,
        [](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            complete(QStringLiteral("Resolved immediately"));
        });
    draftPlanner.beginTo(first, {}, QStringLiteral("Original destination"));
    draftPlanner.beginStopEdit();
    QVERIFY(draftPlanner.replaceDraftEndpoint(second, false));
    QVERIFY(draftPlanner.applyStopEdit());
    QCOMPARE(history.matching(QStringLiteral("Resolved immediately")).size(), 1);
}

void NavigationAddressTest::rejectsBlockedNavigationWrites()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const QPointF first(24.1, 56.9), second(24.2, 57.0);
    SearchHistory blocked(directory.filePath("blocked.json"), &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(QDir().mkdir(directory.filePath("blocked.json")));
    RoutePlanner otherPlanner;
    NavigationHistoryRecorder::Completion failedSave;
    NavigationHistoryRecorder otherRecorder(&otherPlanner, &blocked,
        [&failedSave](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            failedSave = std::move(callback);
        });
    otherPlanner.beginTo(first, {});
    QVERIFY(bool(failedSave));
    failedSave(QStringLiteral("Cannot save"));
    QCOMPARE(blocked.count(), 0);
    QVERIFY(!blocked.error().isEmpty());
    otherPlanner.beginTo(second, {});
    failedSave(QString());
    QCOMPARE(blocked.count(), 0);
    QVERIFY(!blocked.error().isEmpty());
}

void NavigationAddressTest::restoresUnnamedNavigationTarget()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const QPointF first(24.1, 56.9);
    SearchHistory unnamed(directory.filePath("unnamed.json"), &settings, nullptr,
                          SearchHistory::Source::Navigation);
    RoutePlanner unnamedPlanner;
    NavigationHistoryRecorder::Completion completeUnnamed;
    NavigationHistoryRecorder unnamedRecorder(&unnamedPlanner, &unnamed,
        [&completeUnnamed](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            completeUnnamed = std::move(callback);
        });
    unnamedPlanner.beginTo(first, {});
    QVERIFY(bool(completeUnnamed));
    completeUnnamed(QString());
    QCOMPARE(unnamed.count(), 1);
    QCOMPARE(unnamed.data(unnamed.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("56.90000, 24.10000"));
    QCOMPARE(unnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));
    unnamedPlanner.beginTo(first, {});
    completeUnnamed(QString());
    QCOMPARE(unnamed.count(), 1);
    SearchHistory reopenedUnnamed(directory.filePath("unnamed.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    QCOMPARE(reopenedUnnamed.count(), 1);
    QCOMPARE(reopenedUnnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));

    SearchHistory importedUnnamed(directory.filePath("imported-unnamed.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    auto importedEntry = reopenedUnnamed.backupEntries().at(0).toObject();
    importedEntry.remove("displayName");
    QVERIFY(importedUnnamed.importBackup(QJsonArray{importedEntry}));
    RoutePlanner importedPlanner;
    NavigationHistoryRecorder importedRecorder(&importedPlanner, &importedUnnamed,
        [](const QPointF &, NavigationHistoryRecorder::Completion callback) { callback(QString()); });
    importedPlanner.beginTo(first, {});
    QCOMPARE(importedUnnamed.count(), 1);
    QCOMPARE(importedUnnamed.data(importedUnnamed.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("56.90000, 24.10000"));
    QCOMPARE(importedUnnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));
    const auto importedBeforeInvalid = importedUnnamed.backupEntries();
    auto invalidUnnamed = importedEntry;
    invalidUnnamed.insert("latitude", 1000);
    QVERIFY(!importedUnnamed.importBackup(QJsonArray{invalidUnnamed}));
    QCOMPARE(importedUnnamed.backupEntries(), importedBeforeInvalid);
    SearchHistory afterInvalid(directory.filePath("imported-unnamed.json"), &settings, nullptr,
                               SearchHistory::Source::Navigation);
    QCOMPARE(afterInvalid.backupEntries(), importedBeforeInvalid);
    SearchHistory blocked(directory.filePath("blocked.json"), &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(QDir().mkdir(directory.filePath("blocked.json")));
    QVERIFY(!blocked.importBackup(QJsonArray{importedEntry}));
    QCOMPARE(blocked.count(), 0);
}
