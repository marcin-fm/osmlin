#pragma once

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QString>

inline const QJsonObject &poiTypePhrases(const QLocale &locale)
{
    const auto load = [](const QString &language) {
        QFile file(QStringLiteral(":/poi-phrases/") + language + QStringLiteral(".json"));
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    };
    static const auto english = load(QStringLiteral("en"));
    static const auto french = load(QStringLiteral("fr"));
    static const auto german = load(QStringLiteral("de"));
    static const auto arabic = load(QStringLiteral("ar"));
    const auto language = locale.bcp47Name().section(QLatin1Char('-'), 0, 0);
    return language == u"fr" ? french : language == u"de" ? german
         : language == u"ar" ? arabic : english;
}

// Android's MapPoiTypesTranslator uses the localized entry, with English as resource fallback.
inline QString localizedPoiTypePhrases(const QString &key, const QLocale &locale)
{
    // AbstractPoiType::getFormattedKeyName applies this to ordinary POI keys.
    // Language variants require an explicit base type and cannot be inferred here.
    auto formatted = key;
    if (formatted.startsWith(QLatin1String("osmand_")))
        formatted.remove(0, 7);
    formatted.replace(QLatin1Char(':'), QLatin1Char('_'));
    const auto phrases = poiTypePhrases(locale).value(formatted).toString();
    return phrases.isEmpty() ? poiTypePhrases(QLocale::c()).value(formatted).toString() : phrases;
}

inline QString poiTypePhrase(const QString &key, const QLocale &locale = QLocale())
{
    auto phrase = localizedPoiTypePhrases(key, locale).section(u';', 0, 0).trimmed();
    if (phrase.isEmpty()) {
        phrase = key;
        if (phrase.startsWith(QLatin1String("osmand_")))
            phrase.remove(0, 7);
        if (phrase.startsWith(QLatin1String("amenity_")))
            phrase.remove(0, 8);
        phrase = phrase.toLower();
        phrase.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (!phrase.isEmpty())
            phrase.front() = phrase.front().toUpper();
    }
    return phrase;
}
