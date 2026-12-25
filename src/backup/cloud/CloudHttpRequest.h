#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMetaObject>

#include <functional>

// Owns one bounded cloud HTTP request, including reply cancellation and cleanup.
class CloudHttpRequest
{
public:
    struct Result {
        int status = 0;
        QNetworkReply::NetworkError error = QNetworkReply::NoError;
        QByteArray body;
    };

    using Completion = std::function<void(Result)>;

    CloudHttpRequest();
    ~CloudHttpRequest();

    bool busy() const { return m_reply != nullptr; }
    quint64 generation() const { return m_requestId; }
    void get(const QNetworkRequest &request, qsizetype limit, Completion completion);
    void post(const QNetworkRequest &request, const QByteArray &body, qsizetype limit, Completion completion);
    void upload(const QNetworkRequest &request, const QString &filename, const QByteArray &gzip,
                qsizetype limit, Completion completion);
    void cancel();

private:
    void start(QNetworkReply *reply, qsizetype limit, Completion completion);

    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    quint64 m_requestId = 0;
    QMetaObject::Connection m_readyReadConnection;
    QMetaObject::Connection m_finishedConnection;
    QByteArray m_response;
};
