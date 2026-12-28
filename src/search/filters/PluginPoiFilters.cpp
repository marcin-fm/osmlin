#include "PluginPoiFilters.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

PluginPoiFilters::PluginPoiFilters(const PoiFilterRules &rules,
                                   const QHash<QString, QList<PoiCondition>> &conditions)
    : m_rules(rules), m_conditions(conditions)
{
}

std::optional<PluginPoiFilters::Filters> PluginPoiFilters::read(const QString &owner,
                                                                const QJsonArray &items) const
{
    const struct {
        QLocale::Language language;
        const char *openNow;
        const char *openAlways;
    } androidTokens[] = {
        {QLocale::Spanish, "abierto_ahora", "abierto_24/7"},
        {QLocale::Italian, "aperto_adesso", "aperto_24/7"},
        {QLocale::Polish, "otwarte_teraz", "otwarte_24/7"},
        {QLocale::Czech, "otevřeno_nyní", "otevřeno_non-stop"},
        {QLocale::Swedish, "öppna", "öppet_24/7"},
        {QLocale::Finnish, "avoinna_nyt", "avoinna_24/7"},
        {QLocale::Dutch, "nu_geopend", "24/7_geopend"},
    };
    auto openToken = QCoreApplication::translate("PluginPoiTokens", "Open now").toLower().replace(u' ', u'_');
    auto alwaysToken = QCoreApplication::translate("PluginPoiTokens", "Open 24/7").toLower().replace(u' ', u'_');
    const auto language = QLocale().language();
    for (const auto &tokens : androidTokens) {
        if (tokens.language == language) {
            openToken = QString::fromUtf8(tokens.openNow);
            alwaysToken = QString::fromUtf8(tokens.openAlways);
            break;
        }
    }
    // Both Android Portuguese resource variants use the same open-now token.
    // Their 24-hour tokens differ by territory and need separate handling.
    if (language == QLocale::Portuguese)
        openToken = QStringLiteral("aberto_agora");

    Filters filters;
    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto id = item.value(QStringLiteral("filterId")).toString();
        const auto title = item.value(QStringLiteral("name")).toString().simplified();
        const auto key = QStringLiteral("plugin:%1/%2").arg(owner, id);
        if (id.isEmpty() || id.size() > 256 || title.isEmpty() || filters.contains(key))
            continue;
        const auto accepted = QJsonDocument::fromJson(item.value(QStringLiteral("acceptedTypes")).toString().toUtf8());
        const auto categories = m_rules.validatedCategories(accepted.object().toVariantMap());
        if (categories.isEmpty())
            continue;
        PoiConditions conditions;
        QStringList nameWords;
        const auto available = m_rules.availableConditionGroups(categories);
        const auto words = item.value(QStringLiteral("filterByName")).toString().simplified().split(u' ', Qt::SkipEmptyParts);
        for (const auto &word : words) {
            if (word.compare(QLatin1String("open_now"), Qt::CaseInsensitive) == 0
                || word.compare(openToken, Qt::CaseInsensitive) == 0)
                conditions.openNow = true;
            else if (word.compare(QLatin1String("open_24/7"), Qt::CaseInsensitive) == 0
                     || word.compare(alwaysToken, Qt::CaseInsensitive) == 0)
                conditions.openAlways = true;
            else {
                QList<QPair<QString, PoiCondition>> matches;
                for (const auto &group : available) {
                    for (const auto &condition : m_conditions.value(group)) {
                        auto token = condition.key;
                        token.replace(u'_', u':');
                        if (word.contains(u':') && word.compare(token, Qt::CaseInsensitive) == 0)
                            matches.append(qMakePair(group, condition));
                    }
                }
                if (matches.size() == 1)
                    conditions.groups[matches.first().first].append(matches.first().second);
                else
                    nameWords.append(word);
            }
        }
        filters.insert(key, {title, nameWords.join(u' '), categories, conditions});
    }
    return filters;
}

bool PluginPoiFilters::replace(const QString &owner, Filters filters, const QString &selectedKey)
{
    const bool active = !selectedKey.isEmpty() && m_owners.value(owner).contains(selectedKey);
    if (filters.isEmpty())
        m_owners.remove(owner);
    else
        m_owners.insert(owner, std::move(filters));
    return active;
}

const PoiFilterDefinition *PluginPoiFilters::find(const QString &key) const
{
    for (auto owner = m_owners.cbegin(); owner != m_owners.cend(); ++owner) {
        const auto filter = owner->constFind(key);
        if (filter != owner->cend())
            return &filter.value();
    }
    return nullptr;
}
