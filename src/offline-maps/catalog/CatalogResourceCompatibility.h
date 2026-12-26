#pragma once

#include "../MapCatalog.h"

#include <QString>
#include <optional>

namespace CatalogResourceCompatibility {

struct Resource {
    QString archiveName;
    QString fileName;
    MapCatalog::Type type = MapCatalog::Type::Standard;
    bool deprecated = false;
};

std::optional<Resource> classify(const QString &tag, const QString &archiveName);

}
