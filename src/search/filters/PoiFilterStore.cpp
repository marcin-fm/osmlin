#include "PoiFilterStore.h"

#include <QCoreApplication>
#include <QPointer>
#include <QSettings>

PoiFilterStore::PoiFilterStore(const PoiFilterRules &rules) : m_rules(rules)
{
}

void PoiFilterStore::setSettings(QSettings &settings)
{
    ++m_filterRevision;
    ++m_binding;
    m_versions.clear();
    m_previous = nullptr;
    m_settings = &settings;
    const auto filters = settings.value(QStringLiteral("search/poiFilters")).toMap();
    m_filters.clear();
    for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry) {
        const auto filter = entry.value().toMap();
        const auto title = filter.value(QStringLiteral("title")).toString().simplified();
        const auto categories = m_rules.validatedCategories(filter.value(QStringLiteral("categories")).toMap());
        if (entry.key().startsWith(QStringLiteral("user_")) && entry.key() != QStringLiteral("user_custom_id")
            && entry.key() != QStringLiteral("user_by_name") && !title.isEmpty() && !categories.isEmpty()) {
            const auto conditions = m_rules.validatedConditions(categories, filter.value(QStringLiteral("conditions")).toMap());
            m_filters.insert(entry.key(), {title, filter.value(QStringLiteral("name")).toString().simplified(),
                                          categories, conditions});
        }
    }
}

QVariantMap PoiFilterStore::filter(const QString &id) const
{
    const auto entry = m_filters.constFind(id);
    if (entry == m_filters.cend())
        return {};
    return {{QStringLiteral("title"), entry->title}, {QStringLiteral("name"), entry->name},
            {QStringLiteral("categories"), PoiFilterRules::exportCategories(entry->categories)},
            {QStringLiteral("conditions"), PoiFilterRules::exportConditions(entry->conditions)}};
}

bool PoiFilterStore::beginEdit()
{
    // Error observers can read the tentative map, but may not commit it.
    // Reloading settings establishes a fresh map, even at the same address.
    if (m_previous)
        return false;
    const QPointer<PoiFilterStore> self(this);
    const auto revision = ++m_filterRevision;
    setError({});
    return self && revision == m_filterRevision;
}

QString PoiFilterStore::save(const QString &id, const QString &title, const QString &name,
                             const QVariantMap &categories, const QVariantMap &conditions)
{
    if (!beginEdit())
        return {};
    const auto checked = m_rules.validatedCategories(categories);
    if (checked.isEmpty()) {
        setError(QCoreApplication::translate("MapSearch", "Select at least one POI category or type."));
        return {};
    }
    const auto label = title.simplified();
    if (label.isEmpty()) {
        setError(QCoreApplication::translate("MapSearch", "Enter a name for the filter."));
        return {};
    }
    if (!id.isEmpty() && !m_filters.contains(id)) {
        setError(QCoreApplication::translate("MapSearch", "This POI filter no longer exists."));
        return {};
    }
    const auto key = id.isEmpty() ? QStringLiteral("user_") + QString(label).replace(u' ', u'_').toLower() : id;
    if (key == QStringLiteral("user_custom_id") || key == QStringLiteral("user_by_name")) {
        setError(QCoreApplication::translate("MapSearch", "Choose another filter name."));
        return {};
    }
    if (id.isEmpty() && m_filters.contains(key)) {
        setError(QCoreApplication::translate("MapSearch", "A POI filter with this name already exists."));
        return {};
    }
    const auto previous = m_filters;
    m_filters.insert(key, {label, name.simplified(), checked, m_rules.validatedConditions(checked, conditions)});
    if (!commitEdit(previous))
        return {};
    m_versions.insert(key, m_filterRevision);
    return key;
}

bool PoiFilterStore::remove(const QString &id)
{
    if (!beginEdit() || !m_filters.contains(id))
        return false;
    const auto previous = m_filters;
    m_filters.remove(id);
    if (!commitEdit(previous))
        return false;
    m_versions.remove(id);
    return true;
}

void PoiFilterStore::setLoadedRecent(const QStringList &recent)
{
    m_recent = recent;
    ++m_recentRevision;
}

bool PoiFilterStore::saveRecent(const QStringList &recent)
{
    const QPointer<PoiFilterStore> self(this);
    const auto revision = m_recentRevision;
    setError({});
    if (!self || revision != m_recentRevision)
        return false;
    if (m_settings && !saveSetting(QStringLiteral("search/recentPoiFilters"), recent,
                                   QCoreApplication::translate("MapSearch", "Could not save recent POI filters.")))
        return false;
    setLoadedRecent(recent);
    emit recentChanged();
    return true;
}

void PoiFilterStore::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

bool PoiFilterStore::commitEdit(const QMap<QString, PoiFilterDefinition> &previous)
{
    if (!m_settings)
        return true;
    QVariantMap saved;
    for (auto entry = m_filters.cbegin(); entry != m_filters.cend(); ++entry)
        saved.insert(entry.key(), filter(entry.key()));
    const QPointer<PoiFilterStore> self(this);
    const auto revision = m_filterRevision;
    m_previous = &previous;
    const bool ok = saveSetting(QStringLiteral("search/poiFilters"), saved,
                                QCoreApplication::translate("MapSearch", "Could not save POI filters."));
    if (!self || revision != m_filterRevision)
        return false;
    m_previous = nullptr;
    if (!ok)
        m_filters = previous;
    return ok;
}

bool PoiFilterStore::saveSetting(const QString &key, const QVariant &value, const QString &error)
{
    const auto previous = m_settings->value(key);
    const bool existed = m_settings->contains(key);
    m_settings->setValue(key, value);
    m_settings->sync();
    if (m_settings->status() == QSettings::NoError)
        return true;
    if (existed)
        m_settings->setValue(key, previous);
    else
        m_settings->remove(key);
    setError(error);
    return false;
}
