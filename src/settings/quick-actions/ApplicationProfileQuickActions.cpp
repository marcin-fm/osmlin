#include "settings/ApplicationProfiles.h"

#include <QSettings>

#include <cmath>

QVariantMap ApplicationProfiles::savedQuickActionOptions(const QString &id) const
{
    if (id != QLatin1String("add.favorite") && id != QLatin1String("add.marker")
        && id != QLatin1String("gpx.add") && id != QLatin1String("tracks.showhide"))
        return {};
    return m_settings.value(QStringLiteral("quickActions/%1/savedOptions/%2").arg(m_active, id)).toMap();
}

void ApplicationProfiles::setSavedQuickActionOptions(const QString &id, const QVariantMap &options)
{
    if (id != QLatin1String("add.favorite") && id != QLatin1String("add.marker")
        && id != QLatin1String("gpx.add") && id != QLatin1String("tracks.showhide"))
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/savedOptions/%2").arg(m_active, id), options);
    emit quickActionsChanged();
}

void ApplicationProfiles::relocateQuickActionTracks(const QMap<QString, QString> &paths)
{
    m_settings.beginGroup(QStringLiteral("quickActions"));
    const auto profiles = m_settings.childGroups();
    m_settings.endGroup();
    bool changed = false;
    for (const auto &profile : profiles) {
        const auto key = QStringLiteral("quickActions/%1/options/tracks.showhide").arg(profile);
        auto choices = m_settings.value(key).toStringList();
        bool updated = false;
        for (auto &choice : choices) {
            if (paths.contains(choice)) {
                choice = paths.value(choice);
                updated = true;
            }
        }
        if (updated) {
            choices.removeDuplicates();
            m_settings.setValue(key, choices);
            changed = true;
        }
        const auto gpxKey = QStringLiteral("quickActions/%1/savedOptions/gpx.add").arg(profile);
        auto options = m_settings.value(gpxKey).toMap();
        const auto file = options.value(QStringLiteral("track")).toString();
        if (paths.contains(file)) {
            options.insert(QStringLiteral("track"), paths.value(file));
            m_settings.setValue(gpxKey, options);
            changed = true;
        }
    }
    if (changed)
        emit quickActionsChanged();
}

static bool isNavigationPointAction(const QString &id)
{
    return id == QLatin1String("nav.directions") || id == QLatin1String("nav.destination.replace")
        || id == QLatin1String("nav.destination.add") || id == QLatin1String("nav.intermediate.add")
        || id == QLatin1String("navDirectionsFrom") || id == QLatin1String("navReplaceDestination")
        || id == QLatin1String("navAddDestination") || id == QLatin1String("navAddFirstIntermediate");
}

bool ApplicationProfiles::navigationQuickActionManual(const QString &id) const
{
    return isNavigationPointAction(id)
        && m_settings.value(QStringLiteral("quickActions/%1/navigationManual/%2").arg(m_active, id), true).toBool();
}

void ApplicationProfiles::setNavigationQuickActionManual(const QString &id, bool manual)
{
    if (!isNavigationPointAction(id) || navigationQuickActionManual(id) == manual)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/navigationManual/%2").arg(m_active, id), manual);
    emit quickActionsChanged();
}

bool ApplicationProfiles::navigationQuickActionConfirmStop() const
{
    return m_settings.value(QStringLiteral("quickActions/%1/confirmNavigationStop").arg(m_active), false).toBool();
}

void ApplicationProfiles::setNavigationQuickActionConfirmStop(bool confirm)
{
    if (navigationQuickActionConfirmStop() == confirm)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/confirmNavigationStop").arg(m_active), confirm);
    emit quickActionsChanged();
}

QVariantMap ApplicationProfiles::gpxSimulationQuickAction() const
{
    const auto key = QStringLiteral("quickActions/%1/gpxSimulation").arg(m_active);
    const auto saved = m_settings.value(key).toMap();
    return {{QStringLiteral("selected"), saved.value(QStringLiteral("selected"), false)},
            {QStringLiteral("file"), saved.value(QStringLiteral("file"), QString())},
            {QStringLiteral("current"), saved.value(QStringLiteral("current"), false)},
            {QStringLiteral("speedup"), saved.value(QStringLiteral("speedup"), 1.0)},
            {QStringLiteral("cutoff"), saved.value(QStringLiteral("cutoff"), 0)}};
}

void ApplicationProfiles::setGpxSimulationQuickAction(const QVariantMap &options)
{
    const double speedup = options.value(QStringLiteral("speedup"), 1.0).toDouble();
    const int cutoff = options.value(QStringLiteral("cutoff"), 0).toInt();
    if (!std::isfinite(speedup) || speedup < 1 || speedup > 8 || cutoff < 0)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/gpxSimulation").arg(m_active),
                        QVariantMap{{QStringLiteral("selected"), options.value(QStringLiteral("selected"), false).toBool()},
                                    {QStringLiteral("file"), options.value(QStringLiteral("file")).toString()},
                                    {QStringLiteral("current"), options.value(QStringLiteral("current"), false).toBool()},
                                    {QStringLiteral("speedup"), speedup},
                                    {QStringLiteral("cutoff"), cutoff}});
    emit quickActionsChanged();
}
