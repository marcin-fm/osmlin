#include "search/filters/PoiFilterRules.h"
#include "search/filters/PoiCatalog.h"

#include <QtTest>

class PoiFilterRulesTest : public QObject {
    Q_OBJECT
private slots:
    void dropsUnknownAndEmptyCategoriesAndCollapsesAllTypes();
    void serializesAllTypesAsPresentNull();
    void retainsValidSubsetAndRejectsUnknownTypes();
    void rejectsUnavailableConditionsAndPreservesCatalogOrder();
    void combinesCategoryGroupsAfterExclusions();
    void parsesOrderedCatalogueAndReferences();
    void rejectsMalformedCatalogueAfterValidPrefix();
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

void PoiFilterRulesTest::parsesOrderedCatalogueAndReferences()
{
    const QByteArray xml = R"xml(<poi_types>
      <poi_additional name="description" type="text"/>
      <poi_additional_category name="global">
        <poi_additional name="description_long" tag="description" value=" yes "/>
        <poi_additional name="ignored" tag="x" value="y" hidden="true"/>
      </poi_additional_category>
      <poi_category name="food" poi_additional_category="base,remove" excluded_poi_additional_category="global">
        <poi_filter name="places" poi_additional_category="extra" excluded_poi_additional_category="remove">
          <poi_type name="zebra"/>
          <poi_type name="cafe" poi_additional_category="type"/>
          <poi_type name="hidden" hidden="true"/>
          <poi_type name="old" deprecated_of="cafe"/>
          <poi_reference name="museum"/>
        </poi_filter>
        <poi_filter name="empty"/>
        <poi_type name="parking"/>
      </poi_category>
      <poi_category name="culture" top="true">
        <poi_type name="museum" poi_additional_category="art"/>
      </poi_category>
      <poi_category name="osmwiki"/>
      <poi_category name="other"><poi_type name="other_type"/></poi_category>
    </poi_types>)xml";
    const auto catalog = parsePoiCatalog(xml, [](QString key) { return key; });
    QCOMPARE(catalog.registry.size(), 4);
    QCOMPARE(catalog.registry[0].key, QString("food"));
    QCOMPARE(catalog.registry[0].filters, (QStringList{"places", "empty"}));
    QCOMPARE(catalog.registry[0].types, (QStringList{"zebra", "cafe", "hidden", "old", "parking"}));
    QCOMPARE(catalog.searchableCategories.size(), 1);
    QCOMPARE(catalog.searchableCategories[0].key, QString("poi-category:food"));
    QCOMPARE(catalog.searchableFilters.size(), 1);
    QCOMPARE(catalog.searchableFilters[0].key, QString("poi-filter:food/places"));
    QCOMPARE(catalog.searchableFilters[0].categories.value("food"),
             (QStringList{"zebra", "cafe", "hidden", "old"}));
    QCOMPARE(catalog.searchableFilters[0].categories.value("culture"), (QStringList{"museum"}));
    QCOMPARE(catalog.searchableTypes.size(), 4);
    QCOMPARE(catalog.searchableTypes[0].key, QString("poi-type:food/zebra"));
    QCOMPARE(catalog.searchableTypes[1].key, QString("poi-type:food/cafe"));
    QCOMPARE(catalog.searchableTypes[2].key, QString("poi-type:food/parking"));
    QCOMPARE(catalog.searchableTypes[3].key, QString("poi-type:culture/museum"));
    QCOMPARE(catalog.filters.size(), 3);
    QCOMPARE(catalog.filters[0].key, QString("culture"));
    QCOMPARE(catalog.filters[1].key, QString("osmwiki"));
    QCOMPARE(catalog.filters[2].key, QString("parking"));
    QCOMPARE(catalog.rules.types.value("food"), (QStringList{"cafe", "parking", "zebra"}));
    QCOMPARE(catalog.rules.groupsByType.value("food").value("cafe"),
             (QSet<QString>{"base", "extra", "type"}));
    QCOMPARE(catalog.rules.groupsByType.value("food").value("museum"), (QSet<QString>{"art"}));
    QCOMPARE(catalog.rules.excludedGroups.value("food"), (QStringList{"global"}));
    QCOMPARE(catalog.rules.globalGroups, (QSet<QString>{"global"}));
    const auto conditions = catalog.rules.conditions.value("global");
    QCOMPARE(conditions.size(), 1);
    QCOMPARE(conditions[0].key, QString("description_long"));
    QCOMPARE(conditions[0].value, QString("yes"));
    QVERIFY(conditions[0].textFallback);
}

void PoiFilterRulesTest::rejectsMalformedCatalogueAfterValidPrefix()
{
    const auto catalog = parsePoiCatalog(
        QByteArrayLiteral("<poi_types><poi_category name='food' top='true'/>"
                          "<poi_category name='broken'>"),
        [](QString key) { return key; });
    QVERIFY(catalog.filters.isEmpty());
    QVERIFY(catalog.registry.isEmpty());
    QVERIFY(catalog.rules.types.isEmpty());
}

QTEST_APPLESS_MAIN(PoiFilterRulesTest)
#include "PoiFilterRulesTest.moc"
