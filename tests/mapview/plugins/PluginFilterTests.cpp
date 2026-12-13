#include <OsmAndCore/QtExtensions.h>

#include "PluginFilterTest.h"

#include "PluginFilterTokens.h"
#include "search/MapSearch.h"
#include "search/PoiAdditionalNames.h"

#include <OsmAndCore/Data/Amenity.h>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QtTest>

namespace
{
class LocaleGuard
{
public:
    LocaleGuard() : previous_(QLocale()) {}
    ~LocaleGuard() { QLocale::setDefault(previous_); }
    Q_DISABLE_COPY(LocaleGuard)
private:
    QLocale previous_;
};

class TranslatorGuard
{
public:
    explicit TranslatorGuard(QTranslator *translator)
        : translator_(translator), installed_(QCoreApplication::installTranslator(translator)) {}
    ~TranslatorGuard()
    {
        if (installed_)
            QCoreApplication::removeTranslator(translator_);
    }
    bool installed() const { return installed_; }
    Q_DISABLE_COPY(TranslatorGuard)
private:
    QTranslator *translator_;
    bool installed_;
};

QJsonArray filterItems(const QString &id, const QString &input)
{
    return {QJsonObject{{QStringLiteral("filterId"), id},
                        {QStringLiteral("name"), id},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                        {QStringLiteral("filterByName"), input}}};
}
}

void PluginFilterTest::parsesLocalizedTokens_data()
{
    QTest::addColumn<QString>("locale");
    QTest::addColumn<QString>("filterId");
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expectedName");
    QTest::addColumn<bool>("openNow");
    QTest::addColumn<bool>("openAlways");

    const auto add = [](const QByteArray &row, const QString &locale, const QString &id,
                        const QString &input, const QString &name, bool now, bool always) {
        QTest::newRow(row.constData()) << locale << id << input << name << now << always;
    };
    add("spanish", "es_ES", "spanish", "coffee ABIERTO_AHORA abierto_24/7 abierto_manana",
        "coffee abierto_manana", true, true);
    add("italian-both", "it_IT", "italian",
        "coffee APERTO_ADESSO aperto_24/7 aperto_domani open_now open_24/7",
        "coffee aperto_domani", true, true);
    add("italian-now-only", "it_IT", "italian", "aperto_adesso", "", true, false);
    add("italian-always-only", "it_IT", "italian", "aperto_24/7", "", false, true);
    add("polish", "pl_PL", "locale", "coffee OTWARTE_TERAZ otwarte_24/7 otwarte_jutro",
        "coffee otwarte_jutro", true, true);
    add("polish-c-locale", "C", "locale", "otwarte_teraz otwarte_24/7",
        "otwarte_teraz otwarte_24/7", false, false);
    add("czech-both", "cs_CZ", "czech",
        "coffee OTEVŘENO_NYNÍ otevřeno_non-stop zítra open_now open_24/7", "coffee zítra", true, true);
    add("czech-now", "cs_CZ", "czech", "otevřeno_nyní", "", true, false);
    add("czech-always", "cs_CZ", "czech", "otevřeno_non-stop", "", false, true);
    add("czech-c-locale", "C", "czech", "otevřeno_nyní otevřeno_non-stop",
        "otevřeno_nyní otevřeno_non-stop", false, false);
    add("finnish", "fi_FI", "finnish", "coffee AVOINNA_NYT avoinna_24/7 avoinna_huomenna",
        "coffee avoinna_huomenna", true, true);
    add("finnish-english", "fi_FI", "finnish", "open_now OPEN_24/7", "", true, true);
    add("finnish-other-locale", "es_ES", "finnish", "avoinna_nyt avoinna_24/7",
        "avoinna_nyt avoinna_24/7", false, false);
    add("dutch-now", "nl_NL", "dutch", "coffee NU_GEOPEND morgen_geopend",
        "coffee morgen_geopend", true, false);
    add("dutch-always", "nl_NL", "dutch", "24/7_GEOPEND", "", false, true);
    add("dutch-c-locale", "C", "dutch", "nu_geopend 24/7_geopend", "nu_geopend 24/7_geopend", false, false);
    for (const auto *locale : {"pt_PT", "pt_BR", "pt_AO"}) {
        const auto suffix = QString::fromLatin1(locale);
        add(("portuguese-" + suffix).toLatin1(), suffix, suffix,
            "coffee ABERTO_AGORA aberto_amanhã", "coffee aberto_amanhã", true, false);
        add(("portuguese-english-" + suffix).toLatin1(), suffix, suffix,
            "open_now open_24/7", "", true, true);
        add(("portuguese-unresolved-" + suffix).toLatin1(), suffix, suffix,
            "sempre_aberto_(24/7) aberto_24_horas", "sempre_aberto_(24/7) aberto_24_horas", false, false);
    }
    add("portuguese-c-locale", "C", "portuguese", "aberto_agora", "aberto_agora", false, false);
}

void PluginFilterTest::parsesLocalizedTokens()
{
    QFETCH(QString, locale);
    QFETCH(QString, filterId);
    QFETCH(QString, input);
    QFETCH(QString, expectedName);
    QFETCH(bool, openNow);
    QFETCH(bool, openAlways);

    LocaleGuard restoreLocale;
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());
    QLocale::setDefault(QLocale(locale));
    const auto parsed = MapSearch::readPluginFilters(QStringLiteral("example.filters"), filterItems(filterId, input));
    QVERIFY(parsed);
    QCOMPARE(parsed->size(), 1);
    const auto key = QStringLiteral("plugin:example.filters/") + filterId;
    QVERIFY2(parsed->contains(key), qPrintable(key));
    const auto filter = parsed->value(key);
    QCOMPARE(filter.name, expectedName);
    QCOMPARE(filter.conditions.openNow, openNow);
    QCOMPARE(filter.conditions.openAlways, openAlways);
}

void PluginFilterTest::parsesItalianLocaleSwitchFallback()
{
    LocaleGuard restoreLocale;
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());
    const QString input = QStringLiteral("coffee APERTO_ADESSO aperto_24/7 aperto_domani open_now open_24/7");
    const auto items = filterItems(QStringLiteral("italian"), input);
    QLocale::setDefault(QLocale(QStringLiteral("it_IT")));
    const auto italian = MapSearch::readPluginFilters(QStringLiteral("example.filters"), items);
    QVERIFY(italian);
    QCOMPARE(italian->size(), 1);
    QVERIFY(italian->contains(QStringLiteral("plugin:example.filters/italian")));
    const auto filter = italian->value(QStringLiteral("plugin:example.filters/italian"));
    QCOMPARE(filter.name, QStringLiteral("coffee aperto_domani"));
    QVERIFY(filter.conditions.openNow);
    QVERIFY(filter.conditions.openAlways);
    QLocale::setDefault(QLocale::c());
    const auto fallback = MapSearch::readPluginFilters(QStringLiteral("example.filters"), items);
    QVERIFY(fallback);
    QCOMPARE(fallback->size(), 1);
    QVERIFY(fallback->contains(QStringLiteral("plugin:example.filters/italian")));
    const auto fallbackFilter = fallback->value(QStringLiteral("plugin:example.filters/italian"));
    QCOMPARE(fallbackFilter.name, QStringLiteral("coffee APERTO_ADESSO aperto_24/7 aperto_domani"));
    QVERIFY(fallbackFilter.conditions.openNow);
    QVERIFY(fallbackFilter.conditions.openAlways);
}

void PluginFilterTest::parsesTranslatedTokens()
{
    LocaleGuard restoreLocale;
    QLocale::setDefault(QLocale::c());
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());
    const auto parsed = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{
            QJsonObject{{QStringLiteral("filterId"), QStringLiteral("translated")},
                        {QStringLiteral("name"), QStringLiteral("Translated")},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                        {QStringLiteral("filterByName"), QStringLiteral("coffee OUVERT ouvert_24/7 unrelated")}},
            QJsonObject{{QStringLiteral("filterId"), QStringLiteral("english")},
                        {QStringLiteral("name"), QStringLiteral("English")},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                        {QStringLiteral("filterByName"), QStringLiteral("tea OPEN_NOW OPEN_24/7")}}
        });
    QVERIFY(parsed && parsed->size() == 2);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/translated")));
    const auto translated = parsed->value(QStringLiteral("plugin:example.filters/translated"));
    QCOMPARE(translated.name, QStringLiteral("coffee unrelated"));
    QVERIFY(translated.conditions.openNow);
    QVERIFY(translated.conditions.openAlways);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/english")));
    const auto english = parsed->value(QStringLiteral("plugin:example.filters/english"));
    QCOMPARE(english.name, QStringLiteral("tea"));
    QVERIFY(english.conditions.openNow);
    QVERIFY(english.conditions.openAlways);
}

void PluginFilterTest::parsesSeveralFiltersInOneLocale()
{
    LocaleGuard restoreLocale;
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());
    QLocale::setDefault(QLocale(QStringLiteral("sv_SE")));
    const auto parsed = MapSearch::readPluginFilters(QStringLiteral("example.filters"), QJsonArray{
        QJsonObject{{QStringLiteral("filterId"), QStringLiteral("swedish")},
                    {QStringLiteral("name"), QStringLiteral("Swedish")},
                    {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                    {QStringLiteral("filterByName"), QStringLiteral("coffee ÖPPNA ÖPPET_24/7 öppnare")}},
        QJsonObject{{QStringLiteral("filterId"), QStringLiteral("english")},
                    {QStringLiteral("name"), QStringLiteral("English")},
                    {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                    {QStringLiteral("filterByName"), QStringLiteral("OPEN_NOW open_24/7")}},
        QJsonObject{{QStringLiteral("filterId"), QStringLiteral("now")},
                    {QStringLiteral("name"), QStringLiteral("Now")},
                    {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                    {QStringLiteral("filterByName"), QStringLiteral("öppna")}},
        QJsonObject{{QStringLiteral("filterId"), QStringLiteral("always")},
                    {QStringLiteral("name"), QStringLiteral("Always")},
                    {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                    {QStringLiteral("filterByName"), QStringLiteral("öppet_24/7")}}
    });
    QVERIFY(parsed && parsed->size() == 4);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/swedish")));
    const auto local = parsed->value(QStringLiteral("plugin:example.filters/swedish"));
    QCOMPARE(local.name, QStringLiteral("coffee öppnare"));
    QVERIFY(local.conditions.openNow);
    QVERIFY(local.conditions.openAlways);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/english")));
    const auto english = parsed->value(QStringLiteral("plugin:example.filters/english"));
    QVERIFY(english.conditions.openNow);
    QVERIFY(english.conditions.openAlways);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/now")));
    const auto now = parsed->value(QStringLiteral("plugin:example.filters/now"));
    QVERIFY(now.conditions.openNow);
    QVERIFY(!now.conditions.openAlways);
    QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/always")));
    const auto always = parsed->value(QStringLiteral("plugin:example.filters/always"));
    QVERIFY(!always.conditions.openNow);
    QVERIFY(always.conditions.openAlways);
}

void PluginFilterTest::parsesPoiFilterAttributesAndTextFallback()
{
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());
    const auto opening = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        filterItems(QStringLiteral("opening"), QStringLiteral("coffee OPEN_NOW OPEN_24/7")));
    QVERIFY(opening);
    QCOMPARE(opening->size(), 1);
    QVERIFY(opening->contains(QStringLiteral("plugin:example.filters/opening")));
    const auto openingFilter = opening->value(QStringLiteral("plugin:example.filters/opening"));
    const auto attributes = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("access")},
                               {QStringLiteral("name"), QStringLiteral("Accessible")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("coffee wheelchair:yes open_now")}}});
    QVERIFY(attributes && attributes->size() == 1);
    QVERIFY(attributes->contains(QStringLiteral("plugin:example.filters/access")));
    const auto accessible = attributes->value(QStringLiteral("plugin:example.filters/access"));
    QCOMPARE(accessible.name, QStringLiteral("coffee"));
    QVERIFY(accessible.conditions.openNow);
    QCOMPARE(accessible.conditions.groups.value(QStringLiteral("wheelchair_accessibility")).size(), 1);
    const auto textOnly = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("text")},
                               {QStringLiteral("name"), QStringLiteral("Text")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("wheelchair_yes wheelchair:maybe")}}});
    QVERIFY(textOnly && textOnly->size() == 1);
    QVERIFY(textOnly->contains(QStringLiteral("plugin:example.filters/text")));
    const auto text = textOnly->value(QStringLiteral("plugin:example.filters/text"));
    QCOMPARE(text.name, QStringLiteral("wheelchair_yes wheelchair:maybe"));
    QVERIFY(text.conditions.groups.isEmpty());
    const PoiCondition textCondition{QStringLiteral("wheelchair_yes"), QStringLiteral("wheelchair"),
                                     QStringLiteral("yes"), true};
    QVERIFY(textCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("no; YES ;limited")));
    QVERIFY(!textCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("no; yes please")));
    QVERIFY(!textCondition.matchesAdditional(QStringLiteral("other"), QStringLiteral("yes")));
    auto nonTextCondition = textCondition;
    nonTextCondition.textFallback = false;
    QVERIFY(!nonTextCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("yes")));
    QVERIFY(nonTextCondition.matchesAdditional(QStringLiteral("wheelchair_yes"), QString()));

    OsmAnd::Amenity place(nullptr);
    const auto now = QDateTime(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
    place.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("24/7"));
    QVERIFY(openingFilter.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair"), QStringLiteral("yes"));
    QVERIFY(!accessible.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair_yes"), QStringLiteral(""));
    QVERIFY(accessible.conditions.matches(place, now));
    place.decodedValuesOverride.remove(QStringLiteral("wheelchair_yes"));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair"), QStringLiteral("no"));
    QVERIFY(!accessible.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("Mo-Fr 10:00-14:00"));
    QVERIFY(!openingFilter.conditions.matches(place, now));
}

void PluginFilterTest::parsesAdditionalNameAndDuplicateFilterCases()
{
    FrenchPluginTokens translator;
    TranslatorGuard removeTranslator(&translator);
    QVERIFY(removeTranslator.installed());

    auto subtype = std::make_shared<OsmAnd::ObfPoiSectionSubtype>();
    subtype->name = QStringLiteral("contact_phone");
    subtype->tagName = QStringLiteral("telephone");
    OsmAnd::Amenity::DecodedValue decoded;
    decoded.declaration = subtype;
    decoded.value = QStringLiteral("");
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE telephone"), {decoded}),
             QStringLiteral("Cafe telephone"));
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE"), {}),
             QStringLiteral("Cafe CONTACT:PHONE"));
    decoded.value = QString();
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE"), {decoded}),
             QStringLiteral("Cafe CONTACT:PHONE"));
    decoded.value = QStringLiteral("");
    decoded.declaration.reset();
    QCOMPARE(poiRemainingName(QStringLiteral("CONTACT:PHONE"), {decoded}),
             QStringLiteral("CONTACT:PHONE"));

    const auto invalid = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{
            QJsonObject{{QStringLiteral("filterId"), QStringLiteral("same")},
                        {QStringLiteral("name"), QStringLiteral("First")},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")}},
            QJsonObject{{QStringLiteral("filterId"), QStringLiteral("same")},
                        {QStringLiteral("name"), QStringLiteral("Duplicate")},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")}},
            QJsonObject{{QStringLiteral("filterId"), QStringLiteral("invalid")},
                        {QStringLiteral("name"), QStringLiteral("Invalid")},
                        {QStringLiteral("acceptedTypes"), QStringLiteral("not json")}}
        });
    QVERIFY(invalid);
    QCOMPARE(invalid->size(), 1);
    QVERIFY(invalid->contains(QStringLiteral("plugin:example.filters/same")));
    QCOMPARE(invalid->value(QStringLiteral("plugin:example.filters/same")).title,
             QStringLiteral("First"));
}
