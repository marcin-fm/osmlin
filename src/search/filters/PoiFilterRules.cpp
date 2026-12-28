#include "PoiFilterRules.h"

#include <algorithm>

QVariantMap PoiFilterRules::exportCategories(const PoiCategories &categories)
{
    QVariantMap result;
    for (auto entry = categories.cbegin(); entry != categories.cend(); ++entry)
        result.insert(entry.key(), entry.value().isEmpty() ? QVariant::fromValue(nullptr) : QVariant(entry.value()));
    return result;
}

PoiCategories PoiFilterRules::validatedCategories(const QVariantMap &categories) const
{
    PoiCategories result;
    for (auto entry = categories.cbegin(); entry != categories.cend(); ++entry) {
        const auto all = types.constFind(entry.key());
        if (all == types.cend())
            continue;
        // A streamed nullptr can retain its type without QVariant's null flag.
        if (entry.value().typeId() == QMetaType::Nullptr || entry.value().isNull()) {
            result.insert(entry.key(), {});
            continue;
        }
        auto selected = entry.value().toStringList();
        selected.removeIf([&](const QString &type) { return !all->contains(type); });
        selected.removeDuplicates();
        if (selected.isEmpty())
            continue;
        std::sort(selected.begin(), selected.end());
        result.insert(entry.key(), selected == *all ? QStringList{} : selected);
    }
    return result;
}

QSet<QString> PoiFilterRules::availableConditionGroups(const PoiCategories &categories) const
{
    QSet<QString> result;
    for (auto category = categories.cbegin(); category != categories.cend(); ++category) {
        auto available = globalGroups;
        const auto groups = groupsByType.constFind(category.key());
        if (groups != groupsByType.cend()) {
            if (category->isEmpty()) {
                for (const auto &typeGroups : *groups)
                    available.unite(typeGroups);
            } else {
                for (const auto &type : category.value())
                    available.unite(groups->value(type));
            }
        }
        for (const auto &group : excludedGroups.value(category.key()))
            available.remove(group);
        result.unite(available);
    }
    return result;
}

PoiConditions PoiFilterRules::validatedConditions(const PoiCategories &categories, const QVariantMap &selected) const
{
    PoiConditions result;
    result.openNow = selected.value(QStringLiteral("openNow")).toBool();
    result.openAlways = selected.value(QStringLiteral("openAlways")).toBool();
    const auto attributes = selected.value(QStringLiteral("attributes")).toMap();
    const auto available = availableConditionGroups(categories);
    for (auto entry = attributes.cbegin(); entry != attributes.cend(); ++entry) {
        if (!available.contains(entry.key()))
            continue;
        const auto keys = entry.value().toStringList();
        for (const auto &condition : conditions.value(entry.key())) {
            if (keys.contains(condition.key))
                result.groups[entry.key()].append(condition);
        }
    }
    return result;
}

QVariantMap PoiFilterRules::exportConditions(const PoiConditions &selected)
{
    QVariantMap attributes;
    for (auto group = selected.groups.cbegin(); group != selected.groups.cend(); ++group) {
        QStringList keys;
        for (const auto &value : group.value())
            keys.append(value.key);
        attributes.insert(group.key(), keys);
    }
    return {{QStringLiteral("openNow"), selected.openNow}, {QStringLiteral("openAlways"), selected.openAlways},
            {QStringLiteral("attributes"), attributes}};
}
