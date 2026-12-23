#include "search/filters/PluginPoiFilters.h"

#include <QJsonObject>
#include <QLocale>
#include <QtTest>

class PluginPoiFiltersTest : public QObject {
    Q_OBJECT
private slots:
    void parsesValidatedFiltersAndAmbiguousTokens();
    void replacesOnlyTheNamedOwnerAndReportsPriorSelection();
    void recognizesLocaleTokensAndPreservesUnknownWords();
};

static QJsonObject item(const QString &id, const QString &name, const QString &types,
                        const QString &words = {})
{
    return {{"filterId", id}, {"name", name}, {"acceptedTypes", types}, {"filterByName", words}};
}

void PluginPoiFiltersTest::parsesValidatedFiltersAndAmbiguousTokens()
{
    PoiFilterRules rules;
    rules.types = {{"food", {"cafe", "restaurant"}}};
    rules.globalGroups = {"access", "duplicate"};
    rules.conditions = {{"access", {{"wheelchair_yes", "wheelchair", "yes"}}},
                        {"duplicate", {{"shared_yes", "shared", "yes"}}}};
    rules.conditions["access"].append({"shared_yes", "shared", "yes"});
    PluginPoiFilters filters(rules, rules.conditions);
    const auto parsed = filters.read("owner", {
        item("one", "  First  place ", R"({"food":["cafe","unknown"]})",
             "coffee WHEELCHAIR:YES shared:yes wheelchair_yes OPEN_NOW"),
        item("one", "Duplicate", R"({"food":null})"),
        item("bad", "Bad", "not json"),
        item("", "Missing", R"({"food":null})"),
        item("empty", " ", R"({"food":null})")});
    QVERIFY(parsed);
    QCOMPARE(parsed->size(), 1);
    const auto value = parsed->value("plugin:owner/one");
    QCOMPARE(value.title, QString("First place"));
    QCOMPARE(value.categories, (PoiCategories{{"food", {"cafe"}}}));
    QCOMPARE(value.name, QString("coffee shared:yes wheelchair_yes"));
    QVERIFY(value.conditions.openNow);
    QVERIFY(!value.conditions.openAlways);
    QCOMPARE(value.conditions.groups.value("access").size(), 1);
    QCOMPARE(value.conditions.groups.value("access").first().key, QString("wheelchair_yes"));
}

void PluginPoiFiltersTest::replacesOnlyTheNamedOwnerAndReportsPriorSelection()
{
    PoiFilterRules rules;
    rules.types = {{"food", {"cafe"}}};
    PluginPoiFilters filters(rules, rules.conditions);
    const auto first = filters.read("a", {item("one", "One", R"({"food":null})")});
    const auto other = filters.read("b", {item("two", "Two", R"({"food":null})")});
    QVERIFY(first && other);
    QVERIFY(!filters.replace("a", *first, "plugin:a/one"));
    QVERIFY(!filters.replace("b", *other, "plugin:a/one"));
    QVERIFY(filters.find("plugin:a/one"));
    QVERIFY(filters.replace("a", {}, "plugin:a/one"));
    QVERIFY(!filters.find("plugin:a/one"));
    QVERIFY(filters.find("plugin:b/two"));
    QVERIFY(!filters.owners().contains("a"));
    QVERIFY(!filters.replace("a", *first, "plugin:b/two"));
    QVERIFY(!filters.replace("a", {}, QString()));
}

void PluginPoiFiltersTest::recognizesLocaleTokensAndPreservesUnknownWords()
{
    const QLocale previous;
    QLocale::setDefault(QLocale("it_IT"));
    PoiFilterRules rules;
    rules.types = {{"food", {"cafe"}}};
    PluginPoiFilters filters(rules, rules.conditions);
    const auto parsed = filters.read("a", {item("one", "One", R"({"food":null})",
        "coffee APERTO_ADESSO aperto_24/7 open_now tomorrow")});
    QLocale::setDefault(previous);
    QVERIFY(parsed && parsed->size() == 1);
    const auto value = parsed->value("plugin:a/one");
    QCOMPARE(value.name, QString("coffee tomorrow"));
    QVERIFY(value.conditions.openNow);
    QVERIFY(value.conditions.openAlways);
}

QTEST_GUILESS_MAIN(PluginPoiFiltersTest)
#include "PluginPoiFiltersTest.moc"
