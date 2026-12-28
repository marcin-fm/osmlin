#pragma once

#include "search/PoiConditions.h"
#include "search/filters/PoiFilterRules.h"

#include <QJsonArray>
#include <QMap>

#include <optional>

// Owns parsed plugin POI filters and their per-plugin replacement lifecycle.
class PluginPoiFilters
{
public:
    using Filters = QMap<QString, PoiFilterDefinition>;

    explicit PluginPoiFilters(const PoiFilterRules &rules,
                              const QHash<QString, QList<PoiCondition>> &conditions);

    std::optional<Filters> read(const QString &owner, const QJsonArray &items) const;
    bool replace(const QString &owner, Filters filters, const QString &selectedKey);
    const QMap<QString, Filters> &owners() const { return m_owners; }
    const PoiFilterDefinition *find(const QString &key) const;

private:
    const PoiFilterRules &m_rules;
    const QHash<QString, QList<PoiCondition>> &m_conditions;
    QMap<QString, Filters> m_owners;
};
