#include "PoiFilterRules.h"

#include <QtTest>

class PoiFilterRulesTest : public QObject {
    Q_OBJECT
private slots:
    void dropsUnknownAndEmptyCategoriesAndCollapsesAllTypes();
    void serializesAllTypesAsPresentNull();
    void retainsValidSubsetAndRejectsUnknownTypes();
    void rejectsUnavailableConditionsAndPreservesCatalogOrder();
    void combinesCategoryGroupsAfterExclusions();
};

static PoiFilterRules catalogue()
{
    PoiFilterRules rules;
    rules.types = {{"food", {"cafe", "restaurant"}}, {"shop", {"bakery"}}};
    rules.globalGroups = {"wheelchair", "fee"};
    rules.excludedGroups = {{"food", {"fee"}}};
    rules.groupsByType = {{"food", {{"cafe", {"coffee"}}, {"restaurant", {"dinner"}}}}};
    rules.conditions = {
        {"wheelchair", {{"wheelchair_yes", "wheelchair", "yes"}, {"wheelchair_no", "wheelchair", "no"}}},
        {"fee", {{"fee_no", "fee", "no"}}}};
    return rules;
}

void PoiFilterRulesTest::dropsUnknownAndEmptyCategoriesAndCollapsesAllTypes()
{
    const auto rules = catalogue();
    const QVariantMap selected{{"food", QStringList{"restaurant", "unknown", "cafe", "cafe"}},
                               {"shop", QStringList{}}, {"unknown", QVariant::fromValue(nullptr)}};
    const PoiCategories expected{{"food", {}}};
    QCOMPARE(rules.validatedCategories(selected), expected);
}

void PoiFilterRulesTest::retainsValidSubsetAndRejectsUnknownTypes()
{
    const auto rules = catalogue();
    const QVariantMap selected{{"food", QStringList{"restaurant", "unknown", "restaurant"}},
                               {"shop", QStringList{"unknown"}}};
    const PoiCategories expected{{"food", {"restaurant"}}};
    QCOMPARE(rules.validatedCategories(selected), expected);
}

void PoiFilterRulesTest::serializesAllTypesAsPresentNull()
{
    const auto rules = catalogue();
    const PoiCategories categories{{"food", {}}, {"shop", {"bakery"}}};
    const QVariantMap exported = rules.exportCategories(categories);
    QVERIFY(exported.contains("food"));
    QVERIFY(exported.value("food").isNull());
    QCOMPARE(exported.value("shop").toStringList(), QStringList{"bakery"});
    QCOMPARE(rules.validatedCategories(exported), (PoiCategories{{"food", {}}, {"shop", {}}}));
}

void PoiFilterRulesTest::rejectsUnavailableConditionsAndPreservesCatalogOrder()
{
    const auto rules = catalogue();
    const QVariantMap input{{"openNow", true}, {"openAlways", false},
        {"attributes", QVariantMap{{"wheelchair", QStringList{"wheelchair_no", "unknown", "wheelchair_yes"}},
                                   {"fee", QStringList{"fee_no"}}, {"unknown", QStringList{"anything"}}}}};
    const auto selected = rules.validatedConditions({{"food", {"cafe"}}}, input);
    const QVariantMap expected{{"openNow", true}, {"openAlways", false},
        {"attributes", QVariantMap{{"wheelchair", QStringList{"wheelchair_yes", "wheelchair_no"}}}}};
    QCOMPARE(rules.exportConditions(selected), expected);
    QCOMPARE(rules.availableConditionGroups({{"food", {"cafe"}}}),
             (QSet<QString>{"wheelchair", "coffee"}));
}

void PoiFilterRulesTest::combinesCategoryGroupsAfterExclusions()
{
    const auto rules = catalogue();
    QCOMPARE(rules.availableConditionGroups({{"food", {}}, {"shop", {}}}),
             (QSet<QString>{"wheelchair", "fee", "coffee", "dinner"}));
    QVERIFY(rules.availableConditionGroups({}).isEmpty());
}

QTEST_APPLESS_MAIN(PoiFilterRulesTest)
#include "PoiFilterRulesTest.moc"
