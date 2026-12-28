#pragma once

#include "search/PoiConditions.h"

#include <QSet>
#include <QVariantMap>

using PoiCategories = QHash<QString, QStringList>;

struct PoiFilterDefinition {
    QString title;
    QString name;
    PoiCategories categories;
    PoiConditions conditions;
};

// Search populates this catalogue; these rules do not load native resources.
class PoiFilterRules {
public:
    PoiCategories types;
    QSet<QString> globalGroups;
    QHash<QString, QStringList> excludedGroups;
    QHash<QString, QHash<QString, QSet<QString>>> groupsByType;
    QHash<QString, QList<PoiCondition>> conditions;

    static QVariantMap exportCategories(const PoiCategories &categories);
    PoiCategories validatedCategories(const QVariantMap &categories) const;
    QSet<QString> availableConditionGroups(const PoiCategories &categories) const;
    PoiConditions validatedConditions(const PoiCategories &categories, const QVariantMap &selected) const;
    static QVariantMap exportConditions(const PoiConditions &selected);
};
