#include "OfflineArticleText.h"
#include "desktop/GeoLink.h"

#include <QTextDocument>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrl>
#include <QRegularExpression>
#include <QStringList>

namespace {
class OfflineDocument : public QTextDocument
{
    QVariant loadResource(int, const QUrl &) override { return {}; }
};
}

OfflineArticleText::Parsed OfflineArticleText::parse(const QString &source, const QString &articleBase)
{
    Parsed result;
    if (!Qt::mightBeRichText(source)) {
        result.plainText = source.trimmed();
        return result;
    }

    OfflineDocument document;
    document.setHtml(source);
    result.plainText = document.toPlainText().remove(QChar::ObjectReplacementCharacter).trimmed();

    QString heading;
    QStringList paragraphs;
    int level = 0;
    const auto appendSection = [&] {
        const auto text = paragraphs.join(QLatin1Char('\n')).trimmed();
        if (!heading.isEmpty() || !text.isEmpty()) {
            result.sections.append(QVariantMap{{QStringLiteral("heading"), heading},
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

        QString previousUrl;
        for (auto fragment = block.begin(); !fragment.atEnd(); ++fragment) {
            const auto part = fragment.fragment();
            if (!part.isValid())
                continue;
            const auto format = part.charFormat();
            if (format.isImageFormat()) {
                ++result.imageCount;
                const auto image = format.toImageFormat();
                auto name = image.name();
                if (name.startsWith(QLatin1String("//")))
                    name.prepend(QLatin1String("https:"));
                const QUrl imageUrl(name, QUrl::StrictMode);
                const bool web = imageUrl.isValid() && (imageUrl.scheme() == QLatin1String("http")
                    || imageUrl.scheme() == QLatin1String("https")) && !imageUrl.host().isEmpty()
                    && imageUrl.userInfo().isEmpty();
                // Network URLs are passed to the policy-controlled article image cache;
                // never expose imported local paths to the image loader.
                const bool safe = isEmbeddedImage(name) || (web && name.size() <= 2 * 1024 * 1024);
                result.images.append(QVariantMap{{QStringLiteral("source"), safe ? name : QString()},
                                                  {QStringLiteral("alt"), image.stringProperty(QTextFormat::ImageAltText)}});
            }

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
            if (!previousUrl.isEmpty() && previousUrl == encodedUrl && !result.links.isEmpty()) {
                auto link = result.links.takeLast().toMap();
                link[QStringLiteral("text")] = link.value(QStringLiteral("text")).toString() + part.text();
                result.links.append(link);
            } else {
                result.links.append(QVariantMap{{QStringLiteral("text"), part.text()},
                                                {QStringLiteral("url"), encodedUrl}});
            }
            previousUrl = encodedUrl;
        }
    }
    appendSection();
    if (!hasHeadings)
        result.sections.clear();
    return result;
}

QString OfflineArticleText::plainText(const QString &source)
{
    if (!Qt::mightBeRichText(source))
        return source.trimmed();
    OfflineDocument document;
    document.setHtml(source);
    return document.toPlainText().remove(QChar::ObjectReplacementCharacter).trimmed();
}

int OfflineArticleText::imageCount(const QString &source) { return parse(source).imageCount; }

bool OfflineArticleText::isEmbeddedImage(const QString &source)
{
    static const QRegularExpression embedded(
        QStringLiteral("\\Adata:image/(?:png|jpeg|gif|webp);base64,[A-Za-z0-9+/=\\r\\n]+\\z"),
        QRegularExpression::CaseInsensitiveOption);
    return source.size() <= 2 * 1024 * 1024 && embedded.match(source).hasMatch();
}

QVariantList OfflineArticleText::images(const QString &source)
{
    return parse(source).images;
}

QVariantList OfflineArticleText::links(const QString &source, const QString &articleBase)
{
    return parse(source, articleBase).links;
}

QVariantList OfflineArticleText::sections(const QString &source)
{
    return parse(source).sections;
}
