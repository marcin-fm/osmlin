#pragma once

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration>

class QNetworkAccessManager;
class QNetworkReply;

class HelpContent : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
public:
    explicit HelpContent(const QString &cacheDirectory, QObject *parent = nullptr,
                         const QUrl &indexUrl = QUrl(QStringLiteral("https://osmand.net/help-structure.json")));
    Q_INVOKABLE void loadIndex();
    Q_INVOKABLE void loadArticle(const QUrl &url);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE static QString linkKind(const QUrl &base, const QString &link);
    Q_INVOKABLE static QUrl resolveLink(const QUrl &base, const QString &link);
    Q_INVOKABLE static QUrl supportEmail();
    Q_INVOKABLE static int anchorPosition(const QString &html, const QString &anchor);
    Q_INVOKABLE static QString plainArticleText(const QString &html);
    static QString safeArticle(const QByteArray &html, const QUrl &base);

signals:
    void indexReady(const QString &json, bool cached, const QString &error);
    void articleReady(const QUrl &url, const QString &html, bool cached, const QString &error);

private:
    friend class HelpTest;
    QString cachePath(const QString &key) const;
    void fetch(const QUrl &url, const QString &key, bool index);
    QNetworkAccessManager *m_network;
    struct Refresh {
        quint64 generation = 0;
        QNetworkReply *reply = nullptr;
        void cancel();
    };
    Refresh m_index;
    Refresh m_article;
    QString m_cacheDirectory;
    QUrl m_indexUrl;
};
