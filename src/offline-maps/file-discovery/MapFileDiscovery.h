#pragma once

#include "../MapCatalog.h"

#include <QDir>
#include <QList>
#include <QUrl>
#include <QVariantList>
#include <functional>

class MapFileDiscovery
{
public:
    using ElevationValidator = std::function<bool(const QString &)>;

    static QList<QUrl> installedMaps(const QDir &directory, const QList<QUrl> &liveMaps);
    static QVariantList installedRasterSources(const QDir &directory);
    static QList<QUrl> installedElevationFiles(const QDir &directory,
                                               const ElevationValidator &isValidElevation);
};
