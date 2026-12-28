#include <OsmAndCore/QtExtensions.h>

#include "PoiFilterTest.h"
#include "search/MapSearch.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QVariantMap categories{{QStringLiteral("sustenance"), QVariant::fromValue(nullptr)}};
const QString key = QStringLiteral("search/poiFilters");
const QString original = QStringLiteral("user_original");

QVariantMap seed(QSettings &settings)
{
    MapSearch source;
    source.saveCustomFilter({}, "Original", {}, categories);
    const QVariantMap filters{{original, source.customFilter(original)}};
    settings.setValue(key, filters);
    return filters;
}

bool edit(MapSearch &search, bool remove)
{
    return remove ? search.removeCustomFilter(original)
                  : !search.saveCustomFilter({}, "Outer", {}, categories).isEmpty();
}
}

void PoiFilterTest::preservesFilterBindingDuringError_data()
{
    QTest::addColumn<bool>("remove");
    QTest::addColumn<bool>("replace");
    QTest::newRow("save-reload") << false << false;
    QTest::newRow("remove-reload") << true << false;
    QTest::newRow("save-rebind") << false << true;
    QTest::newRow("remove-rebind") << true << true;
}

void PoiFilterTest::preservesFilterBindingDuringError()
{
    QFETCH(bool, remove);
    QFETCH(bool, replace);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings blocked("/dev/null/filter-reentry.ini", QSettings::IniFormat);
    const auto previous = seed(blocked);
    QSettings next(directory.filePath("next.ini"), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(next);
    QCOMPARE(search.saveCustomFilter({}, "Seed", {}, categories), "user_seed");
    search.setSettings(blocked);
    QVERIFY(!search.customFilter(original).isEmpty());
    search.setCategory(original);
    QCOMPARE(search.category(), original);
    QStringList events;
    connect(&search, &MapSearch::filterErrorChanged, this, [&] {
        events << (search.filterError().isEmpty() ? "clear" : "failure");
        if (events.size() != 1)
            return;
        QCOMPARE(search.customFilter(original).isEmpty(), remove);
        QCOMPARE(search.customFilter("user_outer").isEmpty(), remove);
        QCOMPARE(blocked.value(key).toMap(), previous);
        QVERIFY(search.saveCustomFilter({}, "Rejected", {}, categories).isEmpty());
        QVERIFY(!search.removeCustomFilter(original));
        search.setSettings(replace ? next : blocked);
        if (replace)
            QCOMPARE(search.saveCustomFilter({}, "Inner", {}, categories), "user_inner");
    });
    QVERIFY(!edit(search, remove));
    QCOMPARE(search.category(), replace ? QString() : original);
    QCOMPARE(blocked.value(key).toMap(), previous);
    QCOMPARE(search.customFilter(original).isEmpty(), replace);
    QVERIFY(search.customFilter("user_outer").isEmpty());
    QVERIFY(search.customFilter("user_rejected").isEmpty());
    if (!replace) {
        QCOMPARE(events, QStringList{"failure"});
        return;
    }
    QCOMPARE(events, (QStringList{"failure", "clear"}));
    QSettings reopened(next.fileName(), QSettings::IniFormat);
    MapSearch restored;
    restored.setSettings(reopened);
    for (const auto &id : {"user_inner", "user_seed"}) {
        QVERIFY(!search.customFilter(id).isEmpty());
        QCOMPARE(restored.customFilter(id), search.customFilter(id));
    }
    QCOMPARE(reopened.value(key).toMap().size(), 2);
}

void PoiFilterTest::clearsRecentAfterNestedFilterAttempt()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("filters.ini"), QSettings::IniFormat);
    seed(settings);
    MapSearch search;
    search.setSettings(settings);
    search.selectCategory(original);
    const QString recent = QStringLiteral("search/recentPoiFilters");
    QCOMPARE(settings.value(recent).toStringList(), QStringList{original});
    connect(&search, &MapSearch::categoryChanged, this, [&] {
        QVERIFY(!search.removeCustomFilter("absent"));
        QCOMPARE(search.saveCustomFilter({}, "Other", {}, categories), "user_other");
    });
    QSignalSpy changes(&search, &MapSearch::categoriesChanged);
    QVERIFY(search.removeCustomFilter(original));
    QVERIFY(changes.count() >= 2);
    QVERIFY(search.recentCategories().isEmpty());
    QSettings reopened(settings.fileName(), QSettings::IniFormat);
    QVERIFY(reopened.value(recent).toStringList().isEmpty());
    QCOMPARE(reopened.value(key).toMap().keys(), QStringList{"user_other"});
}

void PoiFilterTest::destroysSearchDuringErrorReload()
{
    QSettings blocked("/dev/null/filter-reload.ini", QSettings::IniFormat);
    const auto previous = seed(blocked);
    auto search = std::make_unique<MapSearch>();
    search->setSettings(blocked);
    connect(search.get(), &MapSearch::filterErrorChanged, this, [&] { search->setSettings(blocked); });
    connect(search.get(), &MapSearch::categoriesChanged, this, [&] { search.reset(); });
    QVERIFY(!edit(*search, true));
    QVERIFY(!search);
    QCOMPARE(blocked.value(key).toMap(), previous);
}

void PoiFilterTest::selectsCommittedFiltersDuringFailure()
{
    QSettings blocked("/dev/null/filter-selection.ini", QSettings::IniFormat);
    const auto previous = seed(blocked);
    MapSearch search;
    search.setSettings(blocked);
    int failures = 0;
    connect(&search, &MapSearch::filterErrorChanged, this, [&] {
        if (search.filterError().isEmpty())
            return;
        if (++failures == 1) {
            QVERIFY(!search.customFilter("user_outer").isEmpty());
            search.setCategory("user_outer");
            QVERIFY(search.category().isEmpty());
        } else {
            QCOMPARE(search.customFilter(original).value("title").toString(), "Changed");
            search.setCategory(original);
            QCOMPARE(search.category(), original);
        }
    });
    QVERIFY(!edit(search, false));
    QVERIFY(search.saveCustomFilter(original, "Changed", {}, categories).isEmpty());
    QCOMPARE(failures, 2);
    QCOMPARE(search.category(), original);
    QCOMPARE(search.customFilter(original), previous.value(original).toMap());
    QCOMPARE(blocked.value(key).toMap(), previous);
}

void PoiFilterTest::destroysSearchDuringCategorySelection()
{
    auto search = std::make_unique<MapSearch>();
    QCOMPARE(search->saveCustomFilter({}, "Original", {}, categories), original);
    connect(search.get(), &MapSearch::categoryChanged, this, [&] { search.reset(); });
    search->selectCategory(original);
    QVERIFY(!search);
}

void PoiFilterTest::destroysSearchDuringFilterEdit_data()
{
    QTest::addColumn<bool>("remove");
    QTest::addColumn<QString>("boundary");
    for (const auto &boundary : {"failure", "clear", "success"}) {
        QTest::newRow(qPrintable(QString("save-%1").arg(boundary))) << false << QString(boundary);
        QTest::newRow(qPrintable(QString("remove-%1").arg(boundary))) << true << QString(boundary);
    }
}

void PoiFilterTest::destroysSearchDuringFilterEdit()
{
    QFETCH(bool, remove);
    QFETCH(QString, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const bool success = boundary == "success";
    QSettings settings(success ? directory.filePath("filters.ini") : QString("/dev/null/filter-delete.ini"),
                       QSettings::IniFormat);
    const auto previous = seed(settings);
    auto search = std::make_unique<MapSearch>();
    search->setSettings(settings);
    if (boundary == "clear") {
        QVERIFY(search->saveCustomFilter({}, "Invalid", {}, {}).isEmpty());
        QVERIFY(!search->filterError().isEmpty());
    }
    if (success && remove)
        search->selectCategory(original);
    const auto signal = success ? (remove ? &MapSearch::categoryChanged : &MapSearch::categoriesChanged)
                                : &MapSearch::filterErrorChanged;
    connect(search.get(), signal, this, [&] { search.reset(); });
    QCOMPARE(edit(*search, remove), success);
    QVERIFY(!search);
    if (!success)
        QCOMPARE(settings.value(key).toMap(), previous);
    else
        QCOMPARE(settings.value(key).toMap().size(), remove ? 0 : 2);
}
