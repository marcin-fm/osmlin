#include "MapFileDiscovery.h"

#include <QVariantMap>

QList<QUrl> MapFileDiscovery::installedMaps(const QDir &directory, const QList<QUrl> &liveMaps)
{
    QList<QUrl> maps;
    for (const auto &name : directory.entryList({QStringLiteral("*.obf")},
                                                QDir::Files | QDir::Readable, QDir::Name)) {
        if (MapCatalog::fileType(name) != MapCatalog::Type::Travel)
            maps.append(QUrl::fromLocalFile(directory.absoluteFilePath(name)));
    }
    maps.append(liveMaps);
    return maps;
}

QVariantList MapFileDiscovery::installedRasterSources(const QDir &directory)
{
    QVariantList sources;
    for (const auto &name : directory.entryList({QStringLiteral("*.sqlitedb")},
                                                QDir::Files | QDir::Readable | QDir::NoSymLinks,
                                                QDir::Name)) {
        sources.append(QVariantMap{{QStringLiteral("title"), MapCatalog::fileTitle(name)},
                                   {QStringLiteral("url"), QUrl::fromLocalFile(directory.absoluteFilePath(name))}});
    }
    return sources;
}

QList<QUrl> MapFileDiscovery::installedElevationFiles(const QDir &directory,
                                                       const ElevationValidator &isValidElevation)
{
    QList<QUrl> files;
    if (!isValidElevation)
        return files;
    for (const auto &name : directory.entryList({QStringLiteral("*.tif")},
                                                QDir::Files | QDir::Readable | QDir::NoSymLinks,
                                                QDir::Name)) {
        const auto path = directory.absoluteFilePath(name);
        if (isValidElevation(path))
            files.append(QUrl::fromLocalFile(path));
    }
    return files;
}
