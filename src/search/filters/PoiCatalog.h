#pragma once

#include "PoiFilterRules.h"

#include <QByteArray>
#include <functional>

struct PoiFilter {
    QString key;
    QString title;
    PoiCategories categories;
};

struct PoiCatalog {
    QList<PoiFilter> filters;
    QList<PoiFilter> searchableFilters;
    QList<PoiFilter> searchableCategories;
    QList<PoiFilter> searchableTypes;
    PoiFilterRules rules;
    struct RegistryCategory {
        QString key;
        QStringList filters;
        QStringList types;
    };
    QList<RegistryCategory> registry;
};

PoiCatalog parsePoiCatalog(const QByteArray &data, const std::function<QString(QString)> &title);
const PoiCatalog &sharedPoiCatalog();
