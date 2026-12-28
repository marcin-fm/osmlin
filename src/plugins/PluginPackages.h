#pragma once

#include "PluginDownloadFeeds.h"

#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class ApplicationProfiles;
class MapDownloads;
class MapView;
class OnlineRasterSources;
class QSettings;

class PluginPackages final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QVariantList packages READ packages NOTIFY packagesChanged FINAL)
    Q_PROPERTY(QVariantList quickActions READ quickActions NOTIFY packagesChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QString feedError READ feedError NOTIFY feedErrorChanged FINAL)

public:
    explicit PluginPackages(const QString &directory);
    ~PluginPackages() override;

    QVariantList packages() const;
    QVariantList quickActions() const;
    QString error() const { return m_error; }
    QString feedError() const { return m_downloadFeeds.error(); }
    void restoreEnabledStyles(MapView &map, QSettings &settings, OnlineRasterSources *rasterSources = nullptr,
                              ApplicationProfiles *profiles = nullptr, MapDownloads *downloads = nullptr);

    Q_INVOKABLE bool importPackage(const QUrl &source);
    Q_INVOKABLE bool updatePackage(const QString &key, const QUrl &source);
    Q_INVOKABLE bool exportPackage(const QString &key, const QUrl &destination);
    Q_INVOKABLE bool removePackage(const QString &key);
    Q_INVOKABLE bool setStylePluginEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void retryDownloadFeeds();

signals:
    void packagesChanged();
    void errorChanged();
    void feedErrorChanged();

private:
    struct Plugin {
        struct ActionButton {
            QString id;
            QString path;
            QJsonArray items;
        };

        QString id;
        QString name;
        QString description;
        QStringList renderingPaths;
        QStringList rasterPaths;
        QStringList tileDatabasePaths;
        QStringList activeTileFiles;
        QJsonArray rasterItems;
        QStringList routingPaths;
        QStringList poiPaths;
        QJsonArray poiItems;
        QJsonArray downloadRegions;
        QJsonArray activeDownloadRegions;
        QList<ActionButton> actionButtons;
        QVariantList quickActions;
        bool hasProfiles = false;
        bool enabled = false;

        bool hasSupportedResources() const
        {
            return hasProfiles || !renderingPaths.isEmpty() || !rasterPaths.isEmpty() || !tileDatabasePaths.isEmpty()
                || !rasterItems.isEmpty() || !routingPaths.isEmpty() || !poiPaths.isEmpty() || !poiItems.isEmpty()
                || !actionButtons.isEmpty() || !downloadRegions.isEmpty();
        }
    };

    struct Package {
        QString key;
        QList<Plugin> plugins;
    };

    static QHash<QString, qsizetype> readDeclarations(const QJsonArray &items, Package &package);
    static Package inspect(const QString &path);
    static bool readAssets(const QString &path, const QStringList &paths, QMap<QString, QByteArray> &assets,
                           bool *found = nullptr);
    bool hasConflictingIds(const Package &package) const;
    struct StagedResources;
    bool applyStyles(const Package &package, Plugin &plugin, bool enabled, QString &error, bool validateOnly = false);
    void publishDownloadFeedCatalog(const QString &owner, const QJsonArray &regions,
                                    MapDownloads::PluginCatalog catalog);
    bool finish(const QString &error = {});

    QDir m_directory;
    QList<Package> m_packages;
    QPointer<MapView> m_map;
    QPointer<OnlineRasterSources> m_rasterSources;
    QPointer<ApplicationProfiles> m_profiles;
    QPointer<MapDownloads> m_downloads;
    QPointer<QSettings> m_settings;
    PluginDownloadFeeds m_downloadFeeds;
    QString m_error;
};
