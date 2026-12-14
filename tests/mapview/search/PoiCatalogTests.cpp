#include <OsmAndCore/QtExtensions.h>

#include "PoiFilterTest.h"
#include "search/PoiTypePhrase.h"

#include <QLocale>
#include <QSet>
#include <QXmlStreamReader>
#include <QtTest>

#include <OsmAndCore.h>
#include <OsmAndCore/ICoreResourcesProvider.h>

void PoiFilterTest::resolvesLocalizedPoiPhrases()
{
    const QLocale french(QLocale::French);
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("en_US"))),
             QStringLiteral("Tourist attraction"));
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("fr_CA"))),
             QStringLiteral("Attraction touristique"));
    QCOMPARE(poiTypePhrase(QStringLiteral("attraction"), QLocale(QStringLiteral("pl_PL"))),
             QStringLiteral("Tourist attraction"));
    QCOMPARE(poiTypePhrase(QStringLiteral("unknown_poi_type"), QLocale(QStringLiteral("fr_FR"))),
             QStringLiteral("Unknown poi type"));
    // A missing entry in a supported locale falls back to the English resource.
    QVERIFY(poiTypePhrases(french).value(QStringLiteral("check_date")).toString().isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("check_date"), french), QStringLiteral("Check date"));
    // An unsupported locale uses the English phrase and its synonyms.
    const auto englishRestaurant = localizedPoiTypePhrases(QStringLiteral("restaurant"), QLocale(QLocale::English));
    QVERIFY(englishRestaurant.split(QLatin1Char(';')).contains(QStringLiteral("eatery")));
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("restaurant"), QLocale(QLocale::Polish)), englishRestaurant);
    // Ordinary keys are formatted as in Android's AbstractPoiType, not treated
    // as language variants merely because they contain a colon.
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("osmand_restaurant"), french),
             localizedPoiTypePhrases(QStringLiteral("restaurant"), french));
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("bicycle:track"), french),
             localizedPoiTypePhrases(QStringLiteral("bicycle_track"), french));
    QVERIFY(!localizedPoiTypePhrases(QStringLiteral("bicycle:track"), french).isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("restaurant:fr"), french), QString());
    QCOMPARE(poiTypePhrase(QStringLiteral("unknown_poi_type"), french), QStringLiteral("Unknown poi type"));
    QCOMPARE(poiTypePhrase(QStringLiteral("osmand_foot_prohibited_tunnel"), QLocale::c()),
             QStringLiteral("Foot prohibited tunnel"));
    // Android resource escaping must not leak into extracted POI labels.
    QCOMPARE(poiTypePhrase(QStringLiteral("birds_nest"), QLocale(QLocale::English)),
             QStringLiteral("Bird's nest"));
    QCOMPARE(poiTypePhrase(QStringLiteral("abandoned_poi"), french),
             QStringLiteral("Structure à l'abandon"));
    QCOMPARE(poiTypePhrase(QStringLiteral("node_networks"), QLocale(QLocale::Arabic)),
             QStringLiteral("مجموعة نقاط المشي الخلوي \"الهايكنق\"/ركوب الدراجات"));
}

void PoiFilterTest::checksPoiCatalogVisibility()
{
    // Verify visibility invariants in the actual core POI catalog.
    const auto resources = OsmAnd::getCoreResourcesProvider();
    QVERIFY(resources);
    QXmlStreamReader xml(resources->getResource(QStringLiteral("poi/poi_types.xml")));
    bool descriptionIsTextAdditional = false;
    QSet<QString> nonTopCategories;
    QSet<QString> visibleTypes;
    QSet<QString> topFilters;
    QSet<QString> allFilters;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto attributes = xml.attributes();
            const auto name = attributes.value(u"name").toString();
            if (xml.name() == u"poi_category" && attributes.value(u"top") != u"true"
                && name != u"osmwiki" && name != u"other")
                nonTopCategories.insert(name);
            if (xml.name() == u"poi_type" && attributes.value(u"hidden") != u"true"
                && !attributes.hasAttribute(u"deprecated_of"))
                visibleTypes.insert(name);
            if (xml.name() == u"poi_filter" && attributes.value(u"top") == u"true")
                topFilters.insert(name);
            if (xml.name() == u"poi_filter")
                allFilters.insert(name);
        }
        if (xml.isStartElement() && xml.name() == u"poi_additional"
            && xml.attributes().value(u"name") == u"description"
            && xml.attributes().value(u"type") == u"text")
            descriptionIsTextAdditional = true;
    }
    QVERIFY(!xml.hasError());
    QVERIFY(descriptionIsTextAdditional);
    QVERIFY(nonTopCategories.contains(QStringLiteral("user_defined_other")));
    QVERIFY(!nonTopCategories.contains(QStringLiteral("other")));
    QVERIFY((nonTopCategories & visibleTypes).isEmpty());
    QVERIFY((nonTopCategories & topFilters).isEmpty());
    QVERIFY((nonTopCategories & allFilters).isEmpty());
}
