#include "ApplicationProfiles.h"

#include <QSettings>

namespace {
bool supportsMapQuickActionDialog(const QString &id)
{
    return id == QLatin1String("mapstyle.change") || id == QLatin1String("mapsource.change")
        || id == QLatin1String("mapoverlay.change") || id == QLatin1String("mapunderlay.change");
}

bool supportsMapQuickActionChoices(const QString &id)
{
    return supportsMapQuickActionDialog(id)
        || id == QLatin1String("orientation") || id == QLatin1String("tracks.showhide");
}
}

QStringList ApplicationProfiles::mapQuickActionChoices(const QString &id) const
{
    if (!supportsMapQuickActionChoices(id))
        return {};
    return m_settings.value(QStringLiteral("quickActions/%1/options/%2").arg(m_active, id)).toStringList();
}

void ApplicationProfiles::setMapQuickActionChoices(const QString &id, const QStringList &choices)
{
    if (!supportsMapQuickActionChoices(id))
        return;
    auto unique = choices;
    unique.removeDuplicates();
    m_settings.setValue(QStringLiteral("quickActions/%1/options/%2").arg(m_active, id), unique);
    emit quickActionsChanged();
}

bool ApplicationProfiles::mapQuickActionShowsDialog(const QString &id) const
{
    if (!supportsMapQuickActionDialog(id))
        return false;
    return m_settings.value(QStringLiteral("quickActions/%1/dialog/%2").arg(m_active, id), false).toBool();
}

void ApplicationProfiles::setMapQuickActionShowsDialog(const QString &id, bool show)
{
    if (!supportsMapQuickActionDialog(id))
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/dialog/%2").arg(m_active, id), show);
    emit quickActionsChanged();
}
