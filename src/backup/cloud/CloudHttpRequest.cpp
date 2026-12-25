#include "CloudHttpRequest.h"

#include <QHttpMultiPart>
#include <QNetworkReply>

#include <utility>

CloudHttpRequest::CloudHttpRequest() = default;

CloudHttpRequest::~CloudHttpRequest()
{
    cancel();
}

void CloudHttpRequest::get(const QNetworkRequest &request, qsizetype limit, Completion completion)
{
    start(m_network.get(request), limit, std::move(completion));
}

void CloudHttpRequest::post(const QNetworkRequest &request, const QByteArray &body,
                            qsizetype limit, Completion completion)
{
    start(m_network.post(request, body), limit, std::move(completion));
}

void CloudHttpRequest::upload(const QNetworkRequest &request, const QString &filename,
                              const QByteArray &gzip, qsizetype limit, Completion completion)
{
    auto encodedFilename = filename.toUtf8();
    encodedFilename.replace('"', "%22");
    auto *multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart part;
    part.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=\""
                      + encodedFilename + ".gz\"");
    part.setRawHeader("Content-Type", "application/octet-stream");
    part.setBody(gzip);
    multipart->append(part);
    auto *reply = m_network.post(request, multipart);
    multipart->setParent(reply);
    start(reply, limit, std::move(completion));
}

void CloudHttpRequest::cancel()
{
    ++m_requestId;
    if (auto *reply = std::exchange(m_reply, nullptr)) {
        QObject::disconnect(m_readyReadConnection);
        QObject::disconnect(m_finishedConnection);
        m_readyReadConnection = {};
        m_finishedConnection = {};
        reply->abort();
        reply->deleteLater();
    }
    m_response.clear();
}

void CloudHttpRequest::start(QNetworkReply *reply, qsizetype limit, Completion completion)
{
    cancel();
    const auto requestId = ++m_requestId;
    m_reply = reply;
    m_response.clear();
    reply->setReadBufferSize(64 * 1024);
    m_readyReadConnection = QObject::connect(reply, &QNetworkReply::readyRead, reply, [this, reply, limit, requestId] {
        if (m_requestId != requestId || m_reply != reply)
            return;
        m_response += reply->readAll();
        if (m_response.size() > limit)
            reply->abort();
    });
    m_finishedConnection = QObject::connect(reply, &QNetworkReply::finished, reply,
                     [this, reply, limit, requestId, completion = std::move(completion)]() mutable {
        if (m_requestId != requestId || m_reply != reply)
            return;
        auto *finishedReply = std::exchange(m_reply, nullptr);
        QObject::disconnect(m_readyReadConnection);
        QObject::disconnect(m_finishedConnection);
        m_readyReadConnection = {};
        m_finishedConnection = {};
        m_response += finishedReply->readAll();
        Result result{finishedReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                      finishedReply->error(), std::exchange(m_response, {})};
        finishedReply->deleteLater();
        if (result.body.size() > limit)
            result.body.clear();
        completion(std::move(result));
    });
}
