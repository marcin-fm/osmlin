#include "WikiArticle.h"
#include "OfflineArticleText.h"
#include "WikiArticleTags.h"

#include <utility>

WikiArticle::Article WikiArticle::fromTags(const QHash<QString, QString> &tags,
                                           const QHash<QString, QString> &names,
                                           const QString &title, const QString &preferredLanguage)
{
    const auto tagFor = [](const QString &key, const QString &language) {
        return key + QLatin1Char(':') + language;
    };
    QStringList languages;
    QString longestLanguage;
    qsizetype longestSize = 0;
    auto keys = tags.keys();
    keys.sort();
    for (const auto &key : keys) {
        const auto parts = key.split(QLatin1Char(':'));
        if (parts.size() > 2 || (parts.first() != WikiArticleTags::content && parts.first() != WikiArticleTags::description))
            continue;
        const auto language = parts.size() == 1 ? WikiArticleTags::english : parts.last();
        const auto &value = tags.value(key);
        if (language.isEmpty() || value.trimmed().isEmpty())
            continue;
        if (!languages.contains(language))
            languages.append(language);
        if (parts.first() == WikiArticleTags::content && value.size() > longestSize) {
            longestLanguage = language;
            longestSize = value.size();
        }
    }

    Article result;
    for (const auto &language : std::as_const(languages)) {
        auto body = tags.value(tagFor(WikiArticleTags::content, language));
        if (body.isEmpty())
            body = tags.value(tagFor(WikiArticleTags::description, language));
        if (language == WikiArticleTags::english && body.isEmpty()) {
            body = tags.value(WikiArticleTags::description);
            if (body.isEmpty())
                body = tags.value(WikiArticleTags::content);
        }
        const auto plain = OfflineArticleText::plainText(body);
        if (!plain.isEmpty())
            result.translations.insert(language, {names.value(language, title), plain,
                                                   OfflineArticleText::sections(body),
                                                   OfflineArticleText::links(body, QStringLiteral("https://%1.wikipedia.org/").arg(language)),
                                                   OfflineArticleText::imageCount(body),
                                                   OfflineArticleText::images(body)});
    }

    if (result.translations.contains(preferredLanguage)
        && !tags.value(tagFor(WikiArticleTags::content, preferredLanguage)).isEmpty()) {
        result.language = preferredLanguage;
    } else if (result.translations.contains(WikiArticleTags::english)) {
        result.language = WikiArticleTags::english;
    } else if (result.translations.contains(longestLanguage)) {
        result.language = longestLanguage;
    } else {
        languages.sort();
        for (const auto &language : languages) {
            if (result.translations.contains(language)) {
                result.language = language;
                break;
            }
        }
    }
    return result;
}
