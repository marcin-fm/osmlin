#include <OsmAndCore/QtExtensions.h>

#include "PluginDownloadFeeds.h"
#include "PluginFeedMapping.h"

#include <QNetworkReply>

#include <algorithm>
#include <utility>

namespace {
constexpr qsizetype maxFeedBytes = 2 * 1024 * 1024;
}

PluginDownloadFeeds::PluginDownloadFeeds(QObject *parent)
    : QObject(parent)
{
    m_network.setTransferTimeout(30000);
}

void PluginDownloadFeeds::start(const QString &owner, const QString &sourceName, const QJsonArray &regions, bool retry)
{
    if (!retry) {
        if (m_active.contains(owner)) {
            const auto existing = m_active.value(owner);
            if (existing.sourceName == sourceName && existing.sourceRegions == regions)
                return;
        }
        m_active.insert(owner, {sourceName, regions, regions, ++m_nextGeneration});
    }
    const auto active = m_active.constFind(owner);
    if (active == m_active.cend())
        return;
    const auto generation = active->generation;
    for (qsizetype index = 0; index < active->regions.size(); ++index) {
        const auto region = active->regions.at(index).toObject();
        const auto feed = region.value(QStringLiteral("items-url")).toObject();
        const auto url = PluginFeedMapping::downloadUrl(feed);
        const auto key = owner + u'/' + QString::number(index);
        const auto pending = m_replies.values(owner);
        const bool inFlight = std::any_of(pending.cbegin(), pending.cend(), [&key](QNetworkReply *reply) {
            return reply->property("pluginFeedKey").toString() == key;
        });
        if (url.isEmpty() || region.value(QStringLiteral("dynamic-items")).isArray()
            || inFlight || (retry && !m_errors.contains(key)))
            continue;

        auto *reply = m_network.get(QNetworkRequest(url));
        reply->setProperty("pluginFeedKey", key);
        reply->setReadBufferSize(maxFeedBytes + 1);
        m_replies.insert(owner, reply);
        connect(reply, &QNetworkReply::readyRead, this, [reply] {
            if (reply->bytesAvailable() > maxFeedBytes)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, owner, index, generation, feed, reply] {
            m_replies.remove(owner, reply);
            reply->deleteLater();
            const auto key = owner + u'/' + QString::number(index);
            const auto current = m_active.constFind(owner);
            if (current == m_active.cend() || current->generation != generation)
                return;
            if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > maxFeedBytes) {
                fail(key);
                return;
            }
            const auto mapped = PluginFeedMapping::decode(reply->readAll(), feed);
            if (!mapped) {
                fail(key);
                return;
            }
            auto regions = current->regions;
            if (index < 0 || index >= regions.size()) {
                fail(key);
                return;
            }
            auto target = regions.at(index).toObject();
            target.insert(QStringLiteral("dynamic-items"), *mapped);
            regions.replace(index, target);
            if (!m_catalogReader) {
                fail(key);
                return;
            }
            auto catalog = m_catalogReader(owner, current->sourceName, regions);
            if (!catalog) {
                fail(key);
                return;
            }
            m_active[owner].regions = regions;
            emit catalogReady(owner, regions, std::move(*catalog));
            if (m_errors.remove(key))
                emit errorChanged();
        });
    }
}

void PluginDownloadFeeds::fail(const QString &key)
{
    m_errors.insert(key, tr("Could not load a plugin download catalog. Existing entries remain available."));
    emit errorChanged();
}

void PluginDownloadFeeds::retry()
{
    const auto owners = m_active.keys();
    for (const auto &owner : owners) {
        const auto active = m_active.value(owner);
        start(owner, active.sourceName, active.regions, true);
    }
}

void PluginDownloadFeeds::stop(const QString &owner)
{
    m_active.remove(owner);
    const auto replies = m_replies.values(owner);
    m_replies.remove(owner);
    for (auto *reply : replies) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    bool changed = false;
    for (auto it = m_errors.begin(); it != m_errors.end();) {
        if (it.key().startsWith(owner + u'/')) {
            it = m_errors.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        emit errorChanged();
}
