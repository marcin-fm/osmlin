#pragma once

#include "fixtures/MapDownloadFixtures.h"

#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/WebClient.h>

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QThread>
#include <QUrl>

#include <atomic>
#include <mutex>
#include <utility>

class FixtureForecastClient final : public OsmAnd::WebClient
{
public:
    explicit FixtureForecastClient(QByteArray payload) : m_payload(std::move(payload)) {}

    long long downloadFile(const QString &url, const QString &filename, long long,
                           OsmAnd::IWebClient::DataRequest &request) const override
    {
        const auto ordinal = recordRequest(QUrl(url));
        if (waitForCancel) {
            waiting.store(true);
            int attempt = 0;
            for (; attempt < 400 && !request.queryController->isAborted(); ++attempt)
                QThread::msleep(5);
            cancellationObserved.store(attempt < 400);
            return -1;
        }
        if (ordinal <= skip || ordinal > frames || !MapDownloadFixtures::writeFile(filename, m_payload))
            return -1;
        return QDateTime::currentMSecsSinceEpoch();
    }

    void clearUrls()
    {
        const std::lock_guard lock(m_mutex);
        m_urls.clear();
    }

    qsizetype urlCount() const
    {
        const std::lock_guard lock(m_mutex);
        return m_urls.size();
    }

    QList<QUrl> urlsSnapshot() const
    {
        const std::lock_guard lock(m_mutex);
        return m_urls;
    }

    // Configure before starting a download; only the request log is polled live.
    int frames = 2;
    int skip = 0;
    bool waitForCancel = false;
    mutable std::atomic_bool waiting{false};
    mutable std::atomic_bool cancellationObserved{false};

private:
    qsizetype recordRequest(const QUrl &url) const
    {
        const std::lock_guard lock(m_mutex);
        m_urls.append(url);
        return m_urls.size();
    }

    const QByteArray m_payload;
    mutable std::mutex m_mutex;
    mutable QList<QUrl> m_urls;
};
