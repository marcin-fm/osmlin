#include "PoiCatalog.h"

#include <QXmlStreamReader>
#include <algorithm>
#include <optional>

namespace {
QString poiTypeId(const QString &category, const QString &type)
{
    return QStringLiteral("poi-type:") + category + QLatin1Char('/') + type;
}

QString poiFilterId(const QString &category, const QString &filter)
{
    return QStringLiteral("poi-filter:") + category + QLatin1Char('/') + filter;
}

QString poiCategoryId(const QString &category)
{
    return QStringLiteral("poi-category:") + category;
}

void finalizeCatalog(PoiCatalog &result, const QHash<QString, QString> &typeCategories,
                     const QHash<QString, QStringList> &references, const QSet<QString> &textAdditionalKeys)
{
    auto &filters = result.filters;
    for (auto &conditions : result.rules.conditions) {
        for (auto &condition : conditions) {
            condition.textFallback = condition.tag.size() < condition.key.size()
                && textAdditionalKeys.contains(condition.tag);
        }
    }
    for (auto &types : result.rules.types) {
        types.removeDuplicates();
        std::sort(types.begin(), types.end());
    }
    for (auto it = result.rules.types.cbegin(); it != result.rules.types.cend(); ++it) {
        for (const auto &reference : references.value(it.key())) {
            const auto source = typeCategories.value(reference);
            if (!source.isEmpty() && source != it.key())
                result.rules.groupsByType[it.key()][reference] = result.rules.groupsByType.value(source).value(reference);
        }
    }
    const auto resolveReferences = [&](auto &entries) {
        for (auto &entry : entries) {
            for (const auto &name : references.value(entry.key)) {
                const auto categoryKey = typeCategories.value(name);
                if (categoryKey.isEmpty())
                    continue;
                auto types = entry.categories.find(categoryKey);
                if (types == entry.categories.end())
                    entry.categories.insert(categoryKey, {name});
                else if (!types->isEmpty() && !types->contains(name))
                    types->append(name);
            }
        }
    };
    resolveReferences(filters);
    resolveReferences(result.searchableFilters);
    result.searchableFilters.erase(std::remove_if(result.searchableFilters.begin(), result.searchableFilters.end(),
        [](const auto &entry) { return entry.categories.isEmpty(); }), result.searchableFilters.end());
    filters.erase(std::remove_if(filters.begin(), filters.end(), [](const auto &entry) {
        return entry.categories.isEmpty();
    }), filters.end());
    std::stable_sort(filters.begin(), filters.end(), [](const auto &a, const auto &b) {
        return a.title.localeAwareCompare(b.title) < 0;
    });
}

} // namespace

PoiCatalog parsePoiCatalog(const QByteArray &data, const std::function<QString(QString)> &title)
{
    PoiCatalog result;
    auto &filters = result.filters;
    QXmlStreamReader xml(data);
    QString category;
    QString type;
    QString additionalGroup;
    QSet<QString> categoryGroups;
    QSet<QString> filterGroups;
    bool inFilter = false;
    std::optional<qsizetype> filter;
    std::optional<qsizetype> searchableFilter;
    QHash<QString, QString> typeCategories;
    QHash<QString, QStringList> references;
    QSet<QString> textAdditionalKeys;
    const auto attributes = [&](QStringView name) {
        return xml.attributes().value(name).toString().split(u',', Qt::SkipEmptyParts);
    };
    const auto groups = [&](QSet<QString> inherited) {
        for (const auto &name : attributes(u"poi_additional_category"))
            inherited.insert(name);
        for (const auto &name : attributes(u"excluded_poi_additional_category"))
            inherited.remove(name);
        return inherited;
    };
    while (!xml.atEnd()) {
        xml.readNext();
        const auto element = xml.name();
        if (xml.isEndElement()) {
            if (element == u"poi_category") {
                category.clear();
                categoryGroups.clear();
                filterGroups.clear();
            } else if (element == u"poi_filter") {
                filter.reset();
                searchableFilter.reset();
                inFilter = false;
                filterGroups = categoryGroups;
            } else if (element == u"poi_type") {
                type.clear();
            } else if (element == u"poi_additional_category") {
                additionalGroup.clear();
            }
            continue;
        }
        if (!xml.isStartElement())
            continue;
        const auto name = xml.attributes().value(u"name").toString();
        if (element == u"poi_additional" && xml.attributes().value(u"type") == u"text")
            textAdditionalKeys.insert(name);
        const bool top = xml.attributes().value(u"top") == u"true";
        if (element == u"poi_category") {
            category = name;
            result.registry.append(PoiCatalog::RegistryCategory{name, {}, {}});
            categoryGroups = groups({});
            filterGroups = categoryGroups;
            result.rules.excludedGroups.insert(category, attributes(u"excluded_poi_additional_category"));
            if (top || category == QStringLiteral("osmwiki"))
                filters.append({category, title(category), {{category, {}}}});
            else if (!category.isEmpty() && category != QStringLiteral("other"))
                result.searchableCategories.append(
                    {poiCategoryId(category), title(category), {{category, {}}}});
        } else if (element == u"poi_filter") {
            inFilter = true;
            if (!result.registry.isEmpty() && !category.isEmpty())
                result.registry.last().filters.append(name);
            filterGroups = groups(categoryGroups);
            if (top) {
                filter = filters.size();
                filters.append(PoiFilter{name, title(name), {}});
            } else if (!category.isEmpty() && category != QStringLiteral("other")) {
                searchableFilter = result.searchableFilters.size();
                result.searchableFilters.append(PoiFilter{poiFilterId(category, name), title(name), {}});
            }
        } else if (element == u"poi_type" && !category.isEmpty()) {
            type = name;
            if (!result.registry.isEmpty())
                result.registry.last().types.append(name);
            typeCategories.insert(name, category);
            result.rules.groupsByType[category].insert(type, groups(filterGroups));
            const bool hidden = xml.attributes().value(u"hidden") == u"true";
            if (!hidden && !xml.attributes().hasAttribute(u"deprecated_of"))
                result.rules.types[category].append(name);
            if (!hidden && !xml.attributes().hasAttribute(u"deprecated_of")
                && category != QStringLiteral("other")) {
                const auto id = poiTypeId(category, name);
                if (std::none_of(result.searchableTypes.cbegin(), result.searchableTypes.cend(),
                                 [&](const auto &entry) { return entry.key == id; }))
                    result.searchableTypes.append({id, title(name), {{category, {name}}}});
            }
            if (filter)
                filters[*filter].categories[category].append(name);
            if (searchableFilter)
                result.searchableFilters[*searchableFilter].categories[category].append(name);
            // Android's destination-reached action opens the standard parking filter.
            if ((top || name == QStringLiteral("parking")) && !hidden)
                filters.append({name, title(name), {{category, {name}}}});
        } else if (element == u"poi_reference" && !category.isEmpty()) {
            references[category].append(name);
            if (filter)
                references[filters[*filter].key].append(name);
            if (searchableFilter)
                references[result.searchableFilters[*searchableFilter].key].append(name);
        } else if (element == u"poi_additional_category") {
            additionalGroup = name;
            if (category.isEmpty())
                result.rules.globalGroups.insert(name);
            else if (!type.isEmpty())
                result.rules.groupsByType[category][type].insert(name);
            else {
                if (!inFilter)
                    categoryGroups.insert(name);
                filterGroups.insert(name);
            }
        } else if (element == u"poi_additional" && !additionalGroup.isEmpty()
                   && xml.attributes().value(u"hidden") != u"true") {
            const auto tag = xml.attributes().value(u"tag").toString();
            const auto value = xml.attributes().value(u"value").toString().trimmed();
            if (!name.isEmpty() && !tag.isEmpty() && !value.isEmpty())
                result.rules.conditions[additionalGroup].append({name, tag, value});
        }
    }
    if (xml.hasError())
        return PoiCatalog{};
    finalizeCatalog(result, typeCategories, references, textAdditionalKeys);
    return result;
}
