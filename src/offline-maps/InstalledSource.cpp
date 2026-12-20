#include "MapDownloads.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSettings>
#include <QUrl>

#include <algorithm>
#include <utility>

void MapDownloads::rebuildCatalog()
{
    ++m_catalogRevision;
    m_regionBrowser.regions = m_officialRegions;
    m_entries = m_officialEntries;
    QSet<QString> voices;
    for (const auto &entry : std::as_const(m_entries))
        if (entry.type == MapCatalog::Type::Voice)
            voices.insert(entry.fileName);
    auto owners = m_pluginCatalogs.keys();
    std::sort(owners.begin(), owners.end());
    for (const auto &owner : std::as_const(owners)) {
        const auto &catalog = m_pluginCatalogs[owner];
        m_regionBrowser.regions.append(catalog.regions);
        for (const auto &entry : catalog.entries) {
            if (entry.type == MapCatalog::Type::Voice && voices.contains(entry.fileName))
                continue;
            if (entry.type == MapCatalog::Type::Voice) {
                const bool active = QFileInfo::exists(localPath(entry));
                const bool backup = QFileInfo::exists(QDir(m_directory).filePath(
                    QStringLiteral("backup/") + entry.fileName));
                const auto savedOwner = m_settings
                    ? m_settings->value(installedSourceKey(entry.fileName)).toMap()
                          .value(QStringLiteral("regionId")).toString()
                    : QString();
                if ((active || backup) && (savedOwner.isEmpty() || savedOwner != entry.regionId))
                    continue;
                voices.insert(entry.fileName);
            }
            m_entries.append(entry);
        }
    }
}

QString MapDownloads::installedSourceKey(const QString &fileName)
{
    return QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(fileName));
}

void MapDownloads::rememberInstalledSource(const MapCatalog::Entry &entry)
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto key = installedSourceKey(entry.fileName);
    QVariantMap metadata = m_settings->value(key).toMap();
    const auto retain = [&metadata](const QString &key, const QVariant &value) {
        if (!value.toString().isEmpty())
            metadata.insert(key, value);
    };
    retain(QStringLiteral("name"), entry.title);
    retain(QStringLiteral("source"), entry.sourceName);
    retain(QStringLiteral("firstSubName"), entry.firstSubName);
    retain(QStringLiteral("secondSubName"), entry.secondSubName);
    retain(QStringLiteral("regionId"), entry.regionId);
    retain(QStringLiteral("sourceUrl"), entry.sourceUrl);
    retain(QStringLiteral("description"), entry.description);
    retain(QStringLiteral("downloadActionLabel"), entry.downloadActionLabel);
    if (entry.type == MapCatalog::Type::Gpx) {
        retain(QStringLiteral("catalogId"), entry.catalogId());
    }
    if (entry.type == MapCatalog::Type::Hillshade || entry.type == MapCatalog::Type::Slope
        || entry.type == MapCatalog::Type::Sqlite || entry.type == MapCatalog::Type::DepthContour)
        metadata.insert(QStringLiteral("resourceType"), int(entry.type));
    m_settings->setValue(key, metadata);
    m_settings->sync();
}

void MapDownloads::restoreInstalledSource(MapCatalog::Entry &entry) const
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto key = installedSourceKey(entry.fileName);
    const auto metadata = m_settings->value(key).toMap();
    const auto type = metadata.value(QStringLiteral("resourceType"), int(entry.type)).toInt();
    if (entry.type == MapCatalog::Type::Sqlite
        && (type == int(MapCatalog::Type::Hillshade) || type == int(MapCatalog::Type::Slope)
            || type == int(MapCatalog::Type::Sqlite)))
        entry.type = MapCatalog::Type(type);
    if (entry.type == MapCatalog::Type::Standard && type == int(MapCatalog::Type::DepthContour))
        entry.type = MapCatalog::Type::DepthContour;
    const auto title = metadata.value(QStringLiteral("name")).toString();
    if (!title.isEmpty())
        entry.title = title;
    entry.sourceName = metadata.value(QStringLiteral("source")).toString();
    entry.firstSubName = metadata.value(QStringLiteral("firstSubName")).toString();
    entry.secondSubName = metadata.value(QStringLiteral("secondSubName")).toString();
    entry.regionId = metadata.value(QStringLiteral("regionId")).toString();
    entry.sourceUrl = metadata.value(QStringLiteral("sourceUrl")).toUrl();
    entry.description = metadata.value(QStringLiteral("description")).toString();
    entry.downloadActionLabel = metadata.value(QStringLiteral("downloadActionLabel")).toString();
}
