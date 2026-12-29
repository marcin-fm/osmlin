#include <OsmAndCore/Map/MapPresentationEnvironment.h>

#include "MapLabelPreferences.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>
#include <QSettings>

#include <algorithm>

namespace {
// ConfigureMapUtils.MAP_LANGUAGES_IDS and lang_* in OsmAnd for Android.
// QLocale omits some languages and maps others to aliases (e.g. sh to Serbian).
const QHash<QString, const char *> languageNames{
    {QStringLiteral("en"), QT_TRANSLATE_NOOP("MapLabelPreferences", "English")},
    {QStringLiteral("af"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Afrikaans")},
    {QStringLiteral("als"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Albanian (Tosk)")},
    {QStringLiteral("ar"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Arabic")},
    {QStringLiteral("az"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Azerbaijani")},
    {QStringLiteral("be"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Belarusian")},
    {QStringLiteral("ber"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Berber")},
    {QStringLiteral("bg"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Bulgarian")},
    {QStringLiteral("bn"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Bangla")},
    {QStringLiteral("bpy"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Bishnupriya")},
    {QStringLiteral("br"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Breton")},
    {QStringLiteral("bs"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Bosnian")},
    {QStringLiteral("ca"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Catalan")},
    {QStringLiteral("ceb"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Cebuano")},
    {QStringLiteral("ckb"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Central Kurdish")},
    {QStringLiteral("crh"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Crimean Tatar")},
    {QStringLiteral("cs"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Czech")},
    {QStringLiteral("cy"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Welsh")},
    {QStringLiteral("da"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Danish")},
    {QStringLiteral("de"), QT_TRANSLATE_NOOP("MapLabelPreferences", "German")},
    {QStringLiteral("el"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Greek")},
    {QStringLiteral("eo"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Esperanto")},
    {QStringLiteral("es"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Spanish")},
    {QStringLiteral("et"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Estonian")},
    {QStringLiteral("eu"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Basque")},
    {QStringLiteral("fa"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Persian")},
    {QStringLiteral("fi"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Finnish")},
    {QStringLiteral("fr"), QT_TRANSLATE_NOOP("MapLabelPreferences", "French")},
    {QStringLiteral("fy"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Western Frisian")},
    {QStringLiteral("ga"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Irish")},
    {QStringLiteral("gl"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Galician")},
    {QStringLiteral("he"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Hebrew")},
    {QStringLiteral("hi"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Hindi")},
    {QStringLiteral("hsb"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Upper Sorbian")},
    {QStringLiteral("hr"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Croatian")},
    {QStringLiteral("ht"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Haitian Creole")},
    {QStringLiteral("hu"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Hungarian")},
    {QStringLiteral("hy"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Armenian")},
    {QStringLiteral("id"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Indonesian")},
    {QStringLiteral("is"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Icelandic")},
    {QStringLiteral("it"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Italian")},
    {QStringLiteral("ja"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Japanese")},
    {QStringLiteral("ka"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Georgian")},
    {QStringLiteral("kab"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Kabyle")},
    {QStringLiteral("kk"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Kazakh")},
    {QStringLiteral("kn"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Kannada")},
    {QStringLiteral("ko"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Korean")},
    {QStringLiteral("ku"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Kurdish")},
    {QStringLiteral("la"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Latin")},
    {QStringLiteral("lb"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Luxembourgish")},
    {QStringLiteral("lo"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Lao")},
    {QStringLiteral("lt"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Lithuanian")},
    {QStringLiteral("lv"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Latvian")},
    {QStringLiteral("mi"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Māori")},
    {QStringLiteral("mk"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Macedonian")},
    {QStringLiteral("ml"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Malayalam")},
    {QStringLiteral("mr"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Marathi")},
    {QStringLiteral("ms"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Malay")},
    {QStringLiteral("nds"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Low German")},
    {QStringLiteral("new"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Newar / Nepal Bhasa")},
    {QStringLiteral("nl"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Dutch")},
    {QStringLiteral("nn"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Norwegian Nynorsk")},
    {QStringLiteral("no"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Norwegian Bokmål")},
    {QStringLiteral("nv"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Navajo")},
    {QStringLiteral("oc"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Occitan")},
    {QStringLiteral("os"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Ossetic")},
    {QStringLiteral("pl"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Polish")},
    {QStringLiteral("pms"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Piedmontese")},
    {QStringLiteral("pt"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Portuguese")},
    {QStringLiteral("ro"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Romanian")},
    {QStringLiteral("ru"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Russian")},
    {QStringLiteral("sat"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Santali")},
    {QStringLiteral("sc"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Sardinian")},
    {QStringLiteral("sh"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Serbo-Croatian")},
    {QStringLiteral("sk"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Slovak")},
    {QStringLiteral("sl"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Slovenian")},
    {QStringLiteral("sq"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Albanian")},
    {QStringLiteral("sr"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Serbian (Cyrillic)")},
    {QStringLiteral("sr-latn"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Serbian (Latin)")},
    {QStringLiteral("sv"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Swedish")},
    {QStringLiteral("sw"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Swahili")},
    {QStringLiteral("ta"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Tamil")},
    {QStringLiteral("te"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Telugu")},
    {QStringLiteral("th"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Thai")},
    {QStringLiteral("tl"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Tagalog")},
    {QStringLiteral("tr"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Turkish")},
    {QStringLiteral("uk"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Ukrainian")},
    {QStringLiteral("vi"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Vietnamese")},
    {QStringLiteral("vo"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Volapük")},
    {QStringLiteral("zh"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Chinese")},
    {QStringLiteral("zh-hans"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Simplified Chinese")},
    {QStringLiteral("zh-hant"), QT_TRANSLATE_NOOP("MapLabelPreferences", "Traditional Chinese")},
};
}

QVariantList MapLabelPreferences::languages()
{
    QList<QVariantMap> sorted;
    for (auto it = languageNames.cbegin(); it != languageNames.cend(); ++it) {
        if (it.key() != QLatin1String("en"))
            sorted.append({{QStringLiteral("id"), it.key()}, {QStringLiteral("name"), languageName(it.key())}});
    }
    std::sort(sorted.begin(), sorted.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return QString::localeAwareCompare(a.value(QStringLiteral("name")).toString(),
                                           b.value(QStringLiteral("name")).toString()) < 0;
    });
    QVariantList result;
    for (const auto &id : {QString(), QStringLiteral("en")})
        result.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), languageName(id)}});
    for (const auto &language : sorted)
        result.append(language);
    return result;
}

bool MapLabelPreferences::supports(const QString &language)
{
    return language.isEmpty() || languageNames.contains(language);
}

MapLabelPreferences MapLabelPreferences::load(QSettings &settings, const QString &profile,
                                               bool &transliterationConfigured)
{
    auto language = settings.value(QStringLiteral("map/appearance/") + profile
                                   + QStringLiteral("/labelLanguage")).toString();
    if (!supports(language))
        language.clear();
    const auto transliterateKey = QStringLiteral("map/transliterateLabels");
    transliterationConfigured = settings.contains(transliterateKey);
    return {language, settings.value(transliterateKey, language == QLatin1String("en")).toBool(),
            settings.value(QStringLiteral("map/showLocalLabels"), false).toBool()};
}

void MapLabelPreferences::save(QSettings &settings, const QString &profile) const
{
    settings.setValue(QStringLiteral("map/appearance/") + profile + QStringLiteral("/labelLanguage"), language);
    settings.setValue(QStringLiteral("map/transliterateLabels"), transliterate);
    settings.setValue(QStringLiteral("map/showLocalLabels"), showLocal);
}

QString MapLabelPreferences::languageName(const QString &language)
{
    if (language.isEmpty())
        return QCoreApplication::translate("MapLabelPreferences", "Local names");
    if (const auto *name = languageNames.value(language))
        return QCoreApplication::translate("MapLabelPreferences", name);
    // Wikipedia overlays can also request languages outside the map picker.
    const auto locale = QLocale(language);
    return locale.language() == QLocale::C ? language : QLocale::languageToString(locale.language());
}

bool MapLabelPreferences::operator==(const MapLabelPreferences &other) const
{
    return language == other.language && transliterate == other.transliterate && showLocal == other.showLocal;
}

void MapLabelPreferences::applyTo(OsmAnd::MapPresentationEnvironment &environment, int zoom,
                                  const QString &applicationLanguage) const
{
    using Preference = OsmAnd::MapPresentationEnvironment::LanguagePreference;
    if (zoom < DetailedMapZoom) {
        environment.setLocaleLanguageId(applicationLanguage.isEmpty() || applicationLanguage == QLatin1String("C")
            ? QStringLiteral("en") : applicationLanguage);
        environment.setLanguagePreference(Preference::LocalizedOrNative);
        return;
    }

    environment.setLocaleLanguageId(language);
    auto preference = Preference::NativeOnly;
    if (!language.isEmpty()) {
        if (transliterate)
            preference = showLocal ? Preference::LocalizedOrTransliteratedAndNative : Preference::LocalizedOrTransliterated;
        else
            preference = showLocal ? Preference::LocalizedAndNative : Preference::LocalizedOrNative;
    }
    environment.setLanguagePreference(preference);
}
