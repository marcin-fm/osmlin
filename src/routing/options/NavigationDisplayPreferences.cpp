#include "NavigationDisplayPreferences.h"
#include "SettingsProfileFlags.h"

#include <QSettings>
#include <algorithm>
#include <cmath>

namespace {
bool validDelay(int value)
{
    return QList<int>{0, 5, 10, 15, 20, 25, 30, 45, 60, 90}.contains(value);
}

template<typename T>
void write(QHash<QString, T> &values, const QString &profile, const char *group, T value, QSettings *settings)
{
    values.insert(profile, value);
    if (settings)
        settings->setValue(QStringLiteral("navigation/") + QLatin1String(group) + QLatin1Char('/') + profile, value);
}
}

void NavigationDisplayPreferences::load(QSettings &settings)
{
    m_speedTolerance.clear();
    settings.beginGroup(QStringLiteral("navigation/speedLimitTolerance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double value = settings.value(profile).toDouble(&valid);
        if (valid && std::isfinite(value) && value >= -10.0 && value <= 20.0)
            m_speedTolerance.insert(profile, value);
    }
    settings.endGroup();
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/showArrivalTime"), m_arrivalTime);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/showIntermediateArrivalTime"), m_intermediateArrivalTime);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/snapToRoad"), m_snap);
    RouteSettings::readProfileIntegers(settings, QStringLiteral("navigation/arrivalDistance"), m_arrivalDistance,
                                       [](int value) { return value >= 0 && value <= 3; });
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/alwaysShowSpeedLimit"), m_alwaysSpeed);
    RouteSettings::readProfileIntegers(settings, QStringLiteral("navigation/autoZoom"), m_zoom,
                                       [](int value) { return value >= 0 && value <= 3; });
    RouteSettings::readProfileIntegers(settings, QStringLiteral("navigation/autoFollow"), m_followDelay, validDelay);
}

bool NavigationDisplayPreferences::showArrivalTime(const QString &profile) const { return m_arrivalTime.value(profile, true); }
bool NavigationDisplayPreferences::showIntermediateArrivalTime(const QString &profile) const { return m_intermediateArrivalTime.value(profile, true); }
bool NavigationDisplayPreferences::snapToRoad(const QString &profile) const
{
    return m_snap.value(profile, profile == QLatin1String("car") || profile == QLatin1String("truck")
                        || profile == QLatin1String("motorcycle") || profile == QLatin1String("bicycle")
                        || profile == QLatin1String("moped") || profile == QLatin1String("pedestrian"));
}
int NavigationDisplayPreferences::arrivalDistance(const QString &profile, const QString &effective) const
{ return m_arrivalDistance.value(effective, m_arrivalDistance.value(profile, 1)); }
bool NavigationDisplayPreferences::alwaysShowSpeedLimit(const QString &profile, const QString &effective) const
{ return m_alwaysSpeed.value(effective, m_alwaysSpeed.value(profile)); }
double NavigationDisplayPreferences::speedLimitTolerance(const QString &profile, const QString &effective) const
{ return m_speedTolerance.value(effective, m_speedTolerance.value(profile, 5.0)); }
int NavigationDisplayPreferences::autoZoomScale(const QString &profile) const
{
    const bool driving = profile == QLatin1String("car") || profile == QLatin1String("truck")
        || profile == QLatin1String("motorcycle");
    return m_zoom.value(profile, driving ? 2 : 0);
}
int NavigationDisplayPreferences::autoFollowDelay(const QString &profile, const QString &effective) const
{
    const bool follows = profile == QLatin1String("car") || profile == QLatin1String("truck")
        || profile == QLatin1String("motorcycle") || profile == QLatin1String("bicycle")
        || profile == QLatin1String("moped");
    return m_followDelay.value(effective, follows ? 15 : 0);
}

bool NavigationDisplayPreferences::setShowArrivalTime(const QString &p, bool v, QSettings *s)
{ if (v == showArrivalTime(p)) return false; write(m_arrivalTime, p, "showArrivalTime", v, s); return true; }
bool NavigationDisplayPreferences::setShowIntermediateArrivalTime(const QString &p, bool v, QSettings *s)
{ if (v == showIntermediateArrivalTime(p)) return false; write(m_intermediateArrivalTime, p, "showIntermediateArrivalTime", v, s); return true; }
bool NavigationDisplayPreferences::setSnapToRoad(const QString &p, bool v, QSettings *s)
{ if (v == snapToRoad(p)) return false; write(m_snap, p, "snapToRoad", v, s); return true; }
bool NavigationDisplayPreferences::setArrivalDistance(const QString &p, const QString &e, int v, QSettings *s)
{ if (v < 0 || v > 3 || v == arrivalDistance(p, e)) return false; write(m_arrivalDistance, e, "arrivalDistance", v, s); return true; }
bool NavigationDisplayPreferences::setAlwaysShowSpeedLimit(const QString &p, const QString &e, bool v, QSettings *s)
{ if (v == alwaysShowSpeedLimit(p, e)) return false; write(m_alwaysSpeed, e, "alwaysShowSpeedLimit", v, s); return true; }
bool NavigationDisplayPreferences::setSpeedLimitTolerance(const QString &p, const QString &e, double v,
        double minimum, double maximum, QSettings *s, const std::function<void()> &beforeMutation)
{
    if (!std::isfinite(v)) return false;
    v = std::clamp(v, minimum, maximum);
    if (qFuzzyCompare(v + 1, speedLimitTolerance(p, e) + 1)) return false;
    beforeMutation();
    write(m_speedTolerance, e, "speedLimitTolerance", v, s);
    return true;
}
bool NavigationDisplayPreferences::setAutoZoomScale(const QString &p, int v, QSettings *s)
{ if (v < 0 || v > 3 || v == autoZoomScale(p)) return false; write(m_zoom, p, "autoZoom", v, s); return true; }
bool NavigationDisplayPreferences::setAutoFollowDelay(const QString &p, const QString &e, int v, QSettings *s)
{ if (!validDelay(v) || v == autoFollowDelay(p, e)) return false; write(m_followDelay, e, "autoFollow", v, s); return true; }
bool NavigationDisplayPreferences::toggleAutoZoom(const QString &p, QSettings *s)
{
    const auto key = QStringLiteral("navigation/autoZoomPrevious/") + p;
    if (autoZoomScale(p) != 0) {
        m_previousZoom.insert(p, autoZoomScale(p));
        if (s) s->setValue(key, autoZoomScale(p));
        return setAutoZoomScale(p, 0, s);
    }
    const int previous = s ? s->value(key, 2).toInt() : m_previousZoom.value(p, 2);
    return setAutoZoomScale(p, previous >= 1 && previous <= 3 ? previous : 2, s);
}
