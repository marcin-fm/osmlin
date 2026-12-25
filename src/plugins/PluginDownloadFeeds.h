#pragma once

#include "offline-maps/MapDownloads.h"

#include <QJsonArray>
#include <QMap>
#include <QMultiMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>

#include <functional>
#include <optional>

class QNetworkReply;

class PluginDownloadFeeds final : public QObject
{
    Q_OBJECT

public:
    explicit PluginDownloadFeeds(QObject *parent = nullptr);

    QString error() const { return QStringList(m_errors.values()).join(u'\n'); }
    void setCatalogReader(std::function<std::optional<MapDownloads::PluginCatalog>(
                              const QString &, const QString &, const QJsonArray &)> reader)
    { m_catalogReader = std::move(reader); }
    void start(const QString &owner, const QString &sourceName, const QJsonArray &regions, bool retry = false);
    void stop(const QString &owner);
    void retry();

signals:
    void errorChanged();
    void catalogReady(const QString &owner, const QJsonArray &regions, MapDownloads::PluginCatalog catalog);

private:
    struct ActiveFeed {
        QString sourceName;
        QJsonArray sourceRegions;
        QJsonArray regions;
        quint64 generation = 0;
    };

    void fail(const QString &key);

    QNetworkAccessManager m_network;
    QMultiMap<QString, QNetworkReply *> m_replies;
    QMap<QString, ActiveFeed> m_active;
    QMap<QString, QString> m_errors;
    quint64 m_nextGeneration = 0;
    std::function<std::optional<MapDownloads::PluginCatalog>(const QString &, const QString &,
                                                              const QJsonArray &)> m_catalogReader;
};
