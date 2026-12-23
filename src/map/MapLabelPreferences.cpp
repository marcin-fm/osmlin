#include <OsmAndCore/Map/MapPresentationEnvironment.h>

#include "MapLabelPreferences.h"

#include <QCoreApplication>
#include <QLocale>
#include <QSettings>

#include <algorithm>

namespace {
const QStringList &languageIds()
{
    // See ConfigureMapUtils.MAP_LANGUAGES_IDS in OsmAnd for Android.
    static const auto ids = QStringLiteral(
        "af als ar az be ber bg bn bpy br bs ca ceb ckb crh cs cy da de el eo es et eu "
        "fa fi fr fy ga gl he hi hsb hr ht hu hy id is it ja ka kab kk kn ko ku la lb lo "
        "lt lv mi mk ml mr ms nds new nl nn no nv oc os pl pms pt ro ru sat sc sh sk sl "
        "sq sr sr-latn sv sw ta te th tl tr uk vi vo zh zh-hans zh-hant").split(u' ');
    return ids;
}
}

QVariantList MapLabelPreferences::languages()
{
    QList<QVariantMap> sorted;
    for (const auto &id : languageIds())
        sorted.append({{QStringLiteral("id"), id}, {QStringLiteral("name"), languageName(id)}});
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
    return language.isEmpty() || language == QStringLiteral("en") || languageIds().contains(language);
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
    // Qt's language names omit these script variants and languages.
    static const QHash<QString, QString> overrides{
        {QStringLiteral("als"), QStringLiteral("Albanian (Tosk)")},
        {QStringLiteral("ber"), QStringLiteral("Berber")},
        {QStringLiteral("bpy"), QStringLiteral("Bishnupriya")},
        {QStringLiteral("new"), QStringLiteral("Newar / Nepal Bhasa")},
        {QStringLiteral("pms"), QStringLiteral("Piedmontese")},
        {QStringLiteral("sr"), QStringLiteral("Serbian (Cyrillic)")},
        {QStringLiteral("sr-latn"), QStringLiteral("Serbian (Latin)")},
        {QStringLiteral("zh-hans"), QStringLiteral("Simplified Chinese")},
        {QStringLiteral("zh-hant"), QStringLiteral("Traditional Chinese")}
    };
    const auto custom = overrides.constFind(language);
    if (custom != overrides.cend())
        return *custom;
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
