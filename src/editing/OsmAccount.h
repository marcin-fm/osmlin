#pragma once

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QtQmlIntegration>

class QOAuth2AuthorizationCodeFlow;
class QNetworkRequest;

class OsmAccount : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool available READ available CONSTANT FINAL)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY changed FINAL)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed FINAL)
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(QUrl authorizationUrl READ authorizationUrl NOTIFY changed FINAL)

public:
    explicit OsmAccount(QString clientId,
                        QUrl authorize = QUrl(QStringLiteral("https://www.openstreetmap.org/oauth2/authorize")),
                        QUrl token = QUrl(QStringLiteral("https://www.openstreetmap.org/oauth2/token")));

    bool available() const;
    bool signingIn() const { return m_attempt != nullptr; }
    bool signedIn() const { return !m_token.isEmpty(); }
    QString error() const { return m_error; }
    QUrl authorizationUrl() const { return m_browserUrl; }
    bool authorize(QNetworkRequest &request, const QByteArray &scope) const;

    Q_INVOKABLE void signIn();
    Q_INVOKABLE void signOut();

signals:
    void changed();

private:
    void finish(const QString &error = {});

    const QString m_clientId;
    const QUrl m_authorizeUrl;
    const QUrl m_tokenUrl;
    QOAuth2AuthorizationCodeFlow *m_attempt = nullptr;
    QTimer m_timeout;
    QUrl m_browserUrl;
    QByteArray m_token;
    QString m_error;
};
