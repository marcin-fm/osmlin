#pragma once

#include <QPointF>
#include <QSettings>
#include <QVariantMap>

#include <optional>

// Owns the globally remembered city, independently of the current address path.
class SearchLastCity
{
public:
    struct City {
        QString name;
        QString region;
        quint64 id;
        QPointF location;
    };

    const std::optional<City> &city() const { return m_city; }

    // Match the existing notification contract: loading a named city always
    // notifies, while loading an empty setting notifies only if one was present.
    bool load(QSettings &settings)
    {
        const auto saved = settings.value(QStringLiteral("search/lastCity")).toMap();
        const bool hadCity = m_city.has_value();
        m_city.reset();
        const auto name = saved.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            return hadCity;
        m_city = City{name, saved.value(QStringLiteral("region")).toString(),
                      saved.value(QStringLiteral("id")).toULongLong(),
                      saved.value(QStringLiteral("location")).toPointF()};
        return true;
    }

    bool remember(const City &city, QSettings *settings)
    {
        if (city.region.isEmpty() || (m_city && m_city->region == city.region && m_city->id == city.id))
            return false;
        m_city = city;
        if (settings) {
            settings->setValue(QStringLiteral("search/lastCity"), QVariantMap{
                {QStringLiteral("name"), city.name}, {QStringLiteral("region"), city.region},
                {QStringLiteral("id"), QVariant::fromValue(city.id)}, {QStringLiteral("location"), city.location}});
        }
        return true;
    }

private:
    std::optional<City> m_city;
};
