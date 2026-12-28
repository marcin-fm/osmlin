#include "PoiOverlayConfiguration.h"

#include "articles/WikiArticle.h"
#include "search/MapSearch.h"

#include <algorithm>
#include <utility>

namespace {
QStringList normalized(QStringList keys)
{
    keys.removeAll(QString());
    keys.removeDuplicates();
    keys.sort();
    return keys;
}

template<typename T>
bool replaceIfChanged(T &current, T value)
{
    if (current == value)
        return false;
    current = std::move(value);
    return true;
}
}

bool PoiOverlayConfiguration::setCategories(QStringList categories)
{
    return replaceIfChanged(m_categories, normalized(std::move(categories)));
}

bool PoiOverlayConfiguration::setFilters(QStringList filters)
{
    if (!replaceIfChanged(m_filters, normalized(std::move(filters))))
        return false;
    invalidateFilters();
    return true;
}

bool PoiOverlayConfiguration::setShowLabels(bool show)
{
    return replaceIfChanged(m_showLabels, show);
}

bool PoiOverlayConfiguration::setShowWikipedia(bool show)
{
    return replaceIfChanged(m_showWikipedia, show);
}

bool PoiOverlayConfiguration::setWikipediaEnabled(bool enabled)
{
    return replaceIfChanged(m_wikipediaEnabled, enabled);
}

bool PoiOverlayConfiguration::setLanguages(QStringList languages)
{
    const auto options = WikiArticle::overlayLanguages();
    languages.removeIf([&options](const QString &language) {
        return std::none_of(options.cbegin(), options.cend(), [&language](const QVariant &option) {
            return option.toMap().value(QStringLiteral("id")).toString() == language;
        });
    });
    languages.removeDuplicates();
    languages.sort();
    return replaceIfChanged(m_languages, std::move(languages));
}

bool PoiOverlayConfiguration::synchronize(Snapshot &snapshot, const MapSearch &search) const
{
    auto categories = m_categories;
    const auto wikipedia = QStringLiteral("osmwiki");
    if (!m_wikipediaEnabled)
        categories.removeAll(wikipedia);
    else if (m_showWikipedia && !categories.contains(wikipedia))
        categories.append(wikipedia);
    if (snapshot.categories == categories && snapshot.languages == m_languages
        && snapshot.filterRevision == m_filterRevision && snapshot.showLabels == m_showLabels)
        return false;

    snapshot.categories = std::move(categories);
    snapshot.languages = m_languages;
    snapshot.filterRevision = m_filterRevision;
    snapshot.showLabels = m_showLabels;
    snapshot.queries.clear();
    for (const auto &id : m_filters) {
        const auto query = search.poiQuery(id);
        if (query)
            snapshot.queries.append(*query);
    }
    return true;
}
