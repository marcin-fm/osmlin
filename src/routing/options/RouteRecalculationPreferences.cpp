#include "RecalculationPreferences.h"
#include "SettingsProfileFlags.h"

#include <QSettings>
#include <cmath>

namespace {

bool isValidRouteRecalculationDistance(double distance)
{
    return std::isfinite(distance) && distance >= 0 && distance <= 1609;
}

}

bool RecalculationPreferences::offRoute(const QString &profile) const
{
    return m_offRoute.value(profile, true);
}

bool RecalculationPreferences::setOffRoute(const QString &profile, bool enabled, QSettings *settings)
{
    if (enabled == offRoute(profile))
        return false;
    m_offRoute.insert(profile, enabled);
    if (settings)
        settings->setValue(QStringLiteral("routing/offRouteRecalculation/") + profile, enabled);
    return true;
}

bool RecalculationPreferences::wrongDirection(const QString &profile) const
{
    return m_wrongDirection.value(profile, true);
}

bool RecalculationPreferences::setWrongDirection(const QString &profile, bool enabled, QSettings *settings)
{
    if (enabled == wrongDirection(profile))
        return false;
    m_wrongDirection.insert(profile, enabled);
    if (settings)
        settings->setValue(QStringLiteral("routing/wrongDirectionRecalculation/") + profile, enabled);
    return true;
}

double RecalculationPreferences::distance(const QString &profile) const
{
    return m_distance.value(profile, 0);
}

bool RecalculationPreferences::setDistance(const QString &profile, double value, QSettings *settings)
{
    if (!isValidRouteRecalculationDistance(value) || value == distance(profile))
        return false;
    m_distance.insert(profile, value);
    if (settings)
        settings->setValue(QStringLiteral("routing/recalculationDistance/") + profile, value);
    return true;
}

void RecalculationPreferences::load(QSettings &settings)
{
    RouteSettings::readProfileFlags(settings, QStringLiteral("routing/offRouteRecalculation"), m_offRoute);
    RouteSettings::readProfileFlags(settings, QStringLiteral("routing/wrongDirectionRecalculation"), m_wrongDirection);
    m_distance.clear();
    settings.beginGroup(QStringLiteral("routing/recalculationDistance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double value = settings.value(profile).toDouble(&valid);
        if (valid && isValidRouteRecalculationDistance(value))
            m_distance.insert(profile, value);
    }
    settings.endGroup();
}
