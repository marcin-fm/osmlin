#pragma once

#include <QAbstractListModel>
#include <QMap>
#include <QNetworkAccessManager>
#include <QtQmlIntegration>

#include <memory>

class PluginPackages;
class QJsonArray;

namespace OsmAnd {
class OnlineRasterMapLayerProvider;
}

class OnlineRasterSources : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged FINAL)

public:
    OnlineRasterSources(QString path, QString cacheDirectory,
                        QUrl catalog = QUrl(QStringLiteral("https://download.osmand.net/tile_sources?osmandver=osmlin")));
    ~OnlineRasterSources() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool loading() const { return m_reply != nullptr; }
    QString error() const { return m_error; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool install(const QString &name);
    Q_INVOKABLE QVariantList installedSources() const;
    std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider> provider(const QString &name);

signals:
    void stateChanged();

private:
    friend class PluginPackages;
    struct Definition;
    using Source = std::shared_ptr<const Definition>;
    enum Role { SourceName = Qt::UserRole + 1, Installed, SourceId };

    static QList<Source> readCatalog(const QByteArray &xml);
    static QList<Source> readPluginSources(const QString &pluginId, const QJsonArray &items);
    bool ownsSource(const QString &pluginId, const QString &sourceId) const;
    void setPluginSources(const QString &pluginId, QList<Source> sources);
    bool saveInstalled(const QList<Source> &installed) const;
    void updateRows();
    void setError(QString error);

    const QString m_path;
    const QString m_cacheDirectory;
    const QUrl m_catalogUrl;
    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    QByteArray m_response;
    bool m_responseTooLarge = false;
    QString m_error;
    QList<Source> m_available;
    QList<Source> m_installed;
    QMap<QString, QList<Source>> m_plugins;
    QList<Source> m_rows;
    QHash<QString, std::weak_ptr<OsmAnd::OnlineRasterMapLayerProvider>> m_providers;
};
