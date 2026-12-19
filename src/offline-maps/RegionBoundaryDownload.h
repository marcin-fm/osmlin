#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

class RegionBoundaryDownload final : public QObject
{
    Q_OBJECT
public:
    explicit RegionBoundaryDownload(QObject *parent = nullptr);
    bool active() const { return m_reply != nullptr; }
    QString error() const { return m_error; }
    void start(const QUrl &url, const QString &destination);
    void cancel();

signals:
    void changed();
    void installed();

private:
    void finish(QNetworkReply *reply, const QString &destination);

    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    QByteArray m_data;
    QString m_error;
    bool m_cancelled = false;
    bool m_finalizing = false;
};
