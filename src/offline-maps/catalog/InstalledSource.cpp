#include "InstalledSource.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSettings>
#include <QUrl>

#include <algorithm>
#include <utility>

InstalledSource::InstalledSource(QString directory) : m_directory(std::move(directory))
{
}

QString InstalledSource::key(const QString &fileName)
{
    return QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(fileName));
}

void InstalledSource::remember(const MapCatalog::Entry &entry)
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto sourceKey = key(entry.fileName);
    QVariantMap metadata = m_settings->value(sourceKey).toMap();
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
    m_settings->setValue(sourceKey, metadata);
    m_settings->sync();
}

void InstalledSource::rememberExisting(
    const QList<MapCatalog::Entry> &entries,
    const std::function<QString(const MapCatalog::Entry &)> &localPath)
{
    for (const auto &entry : entries)
        if (entry.type != MapCatalog::Type::Gpx && !entry.sourceName.isEmpty()
            && (QFileInfo::exists(localPath(entry))
                || QFileInfo::exists(QDir(m_directory).filePath(QStringLiteral("backup/") + entry.fileName))))
            remember(entry);
}

bool InstalledSource::acceptsVoice(const MapCatalog::Entry &entry) const
{
    const QDir directory(m_directory);
    const bool active = QFileInfo::exists(directory.filePath(
        entry.incremental ? QStringLiteral("live/") + entry.fileName : entry.fileName));
    const bool backup = QFileInfo::exists(directory.filePath(QStringLiteral("backup/") + entry.fileName));
    const auto savedOwner = m_settings
        ? m_settings->value(key(entry.fileName)).toMap().value(QStringLiteral("regionId")).toString()
        : QString();
    return !(active || backup) || (!savedOwner.isEmpty() && savedOwner == entry.regionId);
}

void InstalledSource::restore(MapCatalog::Entry &entry) const
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto metadata = m_settings->value(key(entry.fileName)).toMap();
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
