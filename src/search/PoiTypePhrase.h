#pragma once

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QString>

// Android's MapPoiTypesTranslator uses the first phrase, then resource fallback.
inline QString poiTypePhrase(const QString &key, const QLocale &locale = QLocale())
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
    const auto &localized = language == u"fr" ? french : language == u"de" ? german
                          : language == u"ar" ? arabic : english;
    auto phrase = localized.value(key).toString();
    if (phrase.isEmpty())
        phrase = english.value(key).toString();
    if (phrase.isEmpty()) {
        phrase = key.toLower();
        phrase.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (!phrase.isEmpty())
            phrase.front() = phrase.front().toUpper();
    }
    return phrase;
}
