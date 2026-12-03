#include "OfflineArticleText.h"
#include "desktop/GeoLink.h"

#include <QTextDocument>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrl>
#include <QRegularExpression>

namespace {
class OfflineDocument : public QTextDocument
{
    QVariant loadResource(int, const QUrl &) override { return {}; }
};
}

QString OfflineArticleText::plainText(const QString &source)
{
    if (Qt::mightBeRichText(source)) {
        OfflineDocument document;
        document.setHtml(source);
        return document.toPlainText().remove(QChar::ObjectReplacementCharacter).trimmed();
    }
    return source.trimmed();
}

int OfflineArticleText::imageCount(const QString &source)
{
    if (!Qt::mightBeRichText(source))
        return 0;
    OfflineDocument document;
    document.setHtml(source);
    int count = 0;
    for (auto block = document.begin(); block != document.end(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto part = it.fragment();
            if (part.isValid() && part.charFormat().isImageFormat())
                ++count;
        }
    }
    return count;
}

bool OfflineArticleText::isEmbeddedImage(const QString &source)
{
    static const QRegularExpression embedded(
        QStringLiteral("\\Adata:image/(?:png|jpeg|gif|webp);base64,[A-Za-z0-9+/=\\r\\n]+\\z"),
        QRegularExpression::CaseInsensitiveOption);
    return source.size() <= 2 * 1024 * 1024 && embedded.match(source).hasMatch();
}

QVariantList OfflineArticleText::images(const QString &source)
{
    QVariantList result;
    if (!Qt::mightBeRichText(source))
        return result;
    OfflineDocument document;
    document.setHtml(source);
    // Network URLs are passed to the policy-controlled article image cache;
    // never expose imported local paths to the image loader.
    for (auto block = document.begin(); block != document.end(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto part = it.fragment();
            if (!part.isValid() || !part.charFormat().isImageFormat())
                continue;
            const auto format = part.charFormat().toImageFormat();
            auto name = format.name();
            if (name.startsWith(QLatin1String("//")))
                name.prepend(QLatin1String("https:"));
            const QUrl url(name, QUrl::StrictMode);
            const bool web = url.isValid() && (url.scheme() == QLatin1String("http")
                || url.scheme() == QLatin1String("https")) && !url.host().isEmpty() && url.userInfo().isEmpty();
            const bool safe = isEmbeddedImage(name) || (web && name.size() <= 2 * 1024 * 1024);
            result.append(QVariantMap{{QStringLiteral("source"), safe ? name : QString()},
                                      {QStringLiteral("alt"), format.stringProperty(QTextFormat::ImageAltText)}});
        }
    }
    return result;
}

QVariantList OfflineArticleText::links(const QString &source, const QString &articleBase)
{
    QVariantList links;
    if (!Qt::mightBeRichText(source))
        return links;
    OfflineDocument document;
    document.setHtml(source);
    for (auto block = document.begin(); block != document.end(); block = block.next()) {
        QString previousUrl;
        for (auto fragment = block.begin(); !fragment.atEnd(); ++fragment) {
            const auto part = fragment.fragment();
            if (!part.isValid())
                continue;
            const auto format = part.charFormat();
            if (!format.isAnchor()) {
                previousUrl.clear();
                continue;
            }
            QUrl url(format.anchorHref().trimmed(), QUrl::StrictMode);
            // Only article paths may inherit an origin. Never turn arbitrary relative
            // paths, protocol-relative URLs, or fragments into external links.
            if (url.isRelative() && url.host().isEmpty()
                && url.path().startsWith(QLatin1String("/wiki/")) && !articleBase.isEmpty())
                url = QUrl(articleBase).resolved(url);
            const auto scheme = url.scheme();
            const bool web = (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
                && !url.host().isEmpty() && url.userInfo().isEmpty();
            if (!url.isValid() || (!web && !GeoLink::parse(url.toString()))) {
                previousUrl.clear();
                continue;
            }
            const auto encodedUrl = url.toString();
            if (!previousUrl.isEmpty() && previousUrl == encodedUrl && !links.isEmpty()) {
                auto link = links.takeLast().toMap();
                link[QStringLiteral("text")] = link.value(QStringLiteral("text")).toString() + part.text();
                links.append(link);
            } else {
                links.append(QVariantMap{{QStringLiteral("text"), part.text()},
                                         {QStringLiteral("url"), encodedUrl}});
            }
            previousUrl = encodedUrl;
        }
    }
    return links;
}

QVariantList OfflineArticleText::sections(const QString &source)
{
    if (!Qt::mightBeRichText(source))
        return {};

    OfflineDocument document;
    document.setHtml(source);
    QVariantList result;
    QString heading;
    QStringList paragraphs;
    int level = 0;
    const auto appendSection = [&] {
        const auto text = paragraphs.join(QLatin1Char('\n')).trimmed();
        if (!heading.isEmpty() || !text.isEmpty()) {
            result.append(QVariantMap{{QStringLiteral("heading"), heading},
                                      {QStringLiteral("level"), level},
                                      {QStringLiteral("body"), text}});
        }
        paragraphs.clear();
    };
    bool hasHeadings = false;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        const auto text = block.text().remove(QChar::ObjectReplacementCharacter);
        const int headingLevel = block.blockFormat().headingLevel();
        if (headingLevel && !text.trimmed().isEmpty()) {
            appendSection();
            heading = text.trimmed();
            level = headingLevel;
            hasHeadings = true;
        } else {
            paragraphs.append(text);
        }
    }
    appendSection();
    return hasHeadings ? result : QVariantList{};
}
