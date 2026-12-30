#include "HelpContent.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrlQuery>

namespace {
constexpr qsizetype maxBytes = 4 * 1024 * 1024;
class SafeDocument : public QTextDocument {
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

bool validIndex(const QByteArray &bytes)
{
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    for (const auto &entry : doc.object().value(QStringLiteral("articles")).toArray()) {
        const auto item = entry.toObject();
        const auto url = item.value(QStringLiteral("url")).toString();
        if (item.value(QStringLiteral("level")).toInt() == 2
            && !item.value(QStringLiteral("label")).toString().trimmed().isEmpty()
            && item.value(QStringLiteral("android")).toBool(true)
            && (url.isEmpty() || url.startsWith(QStringLiteral("/docs/user/"))))
            return true;
    }
    return false;
}

QByteArray readCache(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
        return {};
    return file.readAll();
}
}

QString HelpContent::plainArticleText(const QString &html)
{
    SafeDocument document;
    document.setHtml(html);
    return document.toRawText();
}

HelpContent::HelpContent(const QString &cacheDirectory, QObject *parent, const QUrl &indexUrl)
    : QObject(parent), m_network(new QNetworkAccessManager(this)), m_cacheDirectory(cacheDirectory), m_indexUrl(indexUrl)
{
}

QString HelpContent::cachePath(const QString &key) const
{
    return QDir(m_cacheDirectory).filePath(QString::fromLatin1(
        QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex()));
}

QString HelpContent::linkKind(const QUrl &base, const QString &link)
{
    const QUrl url = base.resolved(QUrl(link.trimmed()));
    if (!url.isValid() || !url.userInfo().isEmpty())
        return QStringLiteral("blocked");
    const QString scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("https") && scheme != QStringLiteral("http"))
        return QStringLiteral("blocked");
    const QString host = url.host().toLower();
    const QString path = url.path().toLower();
    static const QRegularExpression media(QStringLiteral("\\.(png|jpe?g|gif|webp|svg|mp4|webm|pdf)$"));
    if (media.match(path).hasMatch())
        return host.isEmpty() ? QStringLiteral("blocked") : QStringLiteral("external");
    if (scheme == QStringLiteral("https")
        && (host == QStringLiteral("osmand.net") || host == QStringLiteral("docs.osmand.net"))
        && (url.port() == -1 || url.port() == 443))
        return QStringLiteral("article");
    return host.isEmpty() ? QStringLiteral("blocked") : QStringLiteral("external");
}

QUrl HelpContent::resolveLink(const QUrl &base, const QString &link)
{
    return base.resolved(QUrl(link.trimmed()));
}

QUrl HelpContent::supportEmail()
{
    QUrl url(QStringLiteral("mailto:support@osmand.net"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("body"), tr("System: %1\nArchitecture: %2\nQt: %3\n\n")
                       .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
                            QString::fromLatin1(qVersion())));
    url.setQuery(query);
    return url;
}

QString HelpContent::safeArticle(const QByteArray &html, const QUrl &base)
{
    QString text = QString::fromUtf8(html);
    const QRegularExpression article(QStringLiteral("<article\\b[^>]*>([\\s\\S]*?)</article\\s*>"),
                                     QRegularExpression::CaseInsensitiveOption);
    const auto match = article.match(text);
    if (!match.hasMatch())
        return {};
    text = match.captured(1);
    text.remove(QRegularExpression(QStringLiteral("<(script|style|iframe|svg|form)\\b[^>]*>[\\s\\S]*?</\\1\\s*>"),
                                   QRegularExpression::CaseInsensitiveOption));
    SafeDocument document;
    document.setHtml(text);
    QString result;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        QString line;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            QString value = fragment.text().remove(QChar::ObjectReplacementCharacter).toHtmlEscaped();
            if (fragment.charFormat().isImageFormat()) {
                const auto image = fragment.charFormat().toImageFormat();
                const auto imageUrl = resolveLink(base, image.name());
                if (linkKind(base, image.name()) != QStringLiteral("blocked")) {
                    const QString label = image.property(QTextFormat::ImageAltText).toString();
                    value = QStringLiteral("<a href=\"%1\">%2</a>")
                                .arg(imageUrl.toString().toHtmlEscaped(),
                                     (label.isEmpty() ? tr("Open image") : label).toHtmlEscaped());
                }
            }
            for (const auto &name : fragment.charFormat().anchorNames())
                line += QStringLiteral("<a name=\"%1\"></a>").arg(name.toHtmlEscaped());
            const auto href = fragment.charFormat().anchorHref();
            if (!href.isEmpty() && linkKind(base, href) != QStringLiteral("blocked"))
                value = QStringLiteral("<a href=\"%1\">%2</a>")
                            .arg(resolveLink(base, href).toString().toHtmlEscaped(), value);
            line += value;
        }
        if (!line.trimmed().isEmpty()) {
            const int heading = block.blockFormat().headingLevel();
            result += heading ? QStringLiteral("<h%1>%2</h%1>").arg(qBound(1, heading, 6)).arg(line)
                              : QStringLiteral("<p>%1</p>").arg(line);
        }
    }
    return result;
}

int HelpContent::anchorPosition(const QString &html, const QString &anchor)
{
    SafeDocument document;
    document.setHtml(html);
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().anchorNames().contains(anchor))
                return fragment.position();
        }
    }
    return -1;
}

void HelpContent::loadIndex()
{
    fetch(m_indexUrl, QStringLiteral("index"), true);
}

void HelpContent::loadArticle(const QUrl &url)
{
    if (linkKind({}, url.toString()) != QStringLiteral("article")) {
        emit articleReady(url, {}, false, tr("This link cannot be opened in the help reader."));
        return;
    }
    QUrl keyUrl = url;
    keyUrl.setFragment({});
    keyUrl.setQuery(QString());
    if (!keyUrl.path().endsWith(QLatin1Char('/')) && !keyUrl.path().section(QLatin1Char('/'), -1).contains(QLatin1Char('.')))
        keyUrl.setPath(keyUrl.path() + QLatin1Char('/'));
    fetch(keyUrl, keyUrl.toString(), false);
}

void HelpContent::Refresh::cancel()
{
    ++generation;
    if (reply) {
        auto *old = reply;
        reply = nullptr;
        old->abort();
    }
}

void HelpContent::cancel()
{
    m_index.cancel();
    m_article.cancel();
}

void HelpContent::fetch(const QUrl &url, const QString &key, bool index)
{
    auto &refresh = index ? m_index : m_article;
    refresh.cancel();
    const auto generation = refresh.generation;
    const QPointer<HelpContent> owner(this);
    const QString path = cachePath(key);
    const QByteArray cached = readCache(path);
    if (index && validIndex(cached))
        emit indexReady(QString::fromUtf8(cached), true, {});
    else if (!index && !cached.isEmpty()) {
        const QString content = safeArticle(cached, url);
        if (!content.isEmpty())
            emit articleReady(url, content, true, {});
    }
    // A cached result can synchronously close the reader or start another load.
    if (!owner || refresh.generation != generation)
        return;

    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    auto *reply = m_network->get(request);
    refresh.reply = reply;
    connect(reply, &QNetworkReply::redirected, this, [reply, index, url](const QUrl &target) {
        const QUrl resolved = reply->url().resolved(target);
        const bool sameTestOrigin = index && url.scheme() == QStringLiteral("http")
            && url.host() == QStringLiteral("127.0.0.1") && resolved.host() == url.host()
            && resolved.port() == url.port() && resolved.scheme() == url.scheme();
        if (linkKind({}, resolved.toString()) == QStringLiteral("article") || sameTestOrigin)
            reply->redirectAllowed();
        else
            reply->abort();
    });
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > maxBytes)
            reply->abort();
    });
    // Finish outside the reply's signal stack: a reader may destroy the
    // service (and its network manager) while handling the final notification.
    connect(reply, &QNetworkReply::finished, this, [this, reply, index, url, path] {
        reply->deleteLater();
        auto &current = index ? m_index.reply : m_article.reply;
        if (current != reply)
            return;
        current = nullptr;
        const QByteArray bytes = reply->readAll();
        const bool trusted = linkKind({}, reply->url().toString()) == QStringLiteral("article")
            || (index && url.scheme() == QStringLiteral("http") && url.host() == QStringLiteral("127.0.0.1")
                && reply->url().scheme() == url.scheme() && reply->url().host() == url.host()
                && reply->url().port() == url.port());
        const QString rendered = index ? QString() : safeArticle(bytes, reply->url());
        const bool success = reply->error() == QNetworkReply::NoError && trusted
            && bytes.size() <= maxBytes && (index ? validIndex(bytes) : !rendered.isEmpty());
        if (success) {
            QDir().mkpath(m_cacheDirectory);
            QSaveFile file(path);
            if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size())
                file.commit();
            if (index)
                emit indexReady(QString::fromUtf8(bytes), false, {});
            else
                emit articleReady(url, rendered, false, {});
        } else {
            const QString error = tr("Could not load online help. Check your connection and try again.");
            if (index)
                emit indexReady({}, false, error);
            else
                emit articleReady(url, {}, false, error);
        }
    }, Qt::QueuedConnection);
}
