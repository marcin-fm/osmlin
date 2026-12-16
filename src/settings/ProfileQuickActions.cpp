#include "ApplicationProfiles.h"

namespace {
const QStringList &quickActionIds()
{
    static const QStringList ids{QStringLiteral("orientation"), QStringLiteral("tilt"),
                                 QStringLiteral("search"), QStringLiteral("configureMap"),
                                 QStringLiteral("zoomIn"), QStringLiteral("zoomOut"),
                                 QStringLiteral("myLocation"), QStringLiteral("navigationStartStop"),
                                 QStringLiteral("navigationPauseResume"), QStringLiteral("navDirectionsFrom"),
                                 QStringLiteral("navReplaceDestination"), QStringLiteral("navAddDestination"),
                                 QStringLiteral("navAddFirstIntermediate"), QStringLiteral("favorites.showhide"),
                                 QStringLiteral("gpx.showhide"), QStringLiteral("nav.voice"),
                                 QStringLiteral("add.favorite"), QStringLiteral("add.marker"), QStringLiteral("gpx.add"),
                                 QStringLiteral("tracks.showhide"),
                                 QStringLiteral("mapstyle.change"), QStringLiteral("mapsource.change"),
                                 QStringLiteral("mapoverlay.showhide"), QStringLiteral("mapunderlay.showhide"),
                                 QStringLiteral("daynight.switch"), QStringLiteral("map.scroll.up"),
                                 QStringLiteral("map.scroll.down"), QStringLiteral("map.scroll.left"),
                                 QStringLiteral("map.scroll.right"), QStringLiteral("mapoverlay.change"),
                                 QStringLiteral("mapunderlay.change"), QStringLiteral("nav.startstop"),
                                 QStringLiteral("nav.resumepause"), QStringLiteral("nav.directions"),
                                 QStringLiteral("nav.destination.replace"), QStringLiteral("nav.destination.add"),
                                 QStringLiteral("nav.intermediate.add"), QStringLiteral("change.profile.next"),
                                 QStringLiteral("change.profile.previous"), QStringLiteral("nav.autozoom"),
                                 QStringLiteral("nav.destination.remove"), QStringLiteral("location.simulation"),
                                 QStringLiteral("navigation.view.showhide")};
    return ids;
}
}

bool ApplicationProfiles::quickActionsEnabled() const
{
    return m_settings.value(QStringLiteral("quickActions/") + m_active + QStringLiteral("/enabled"), false).toBool();
}

void ApplicationProfiles::setQuickActionsEnabled(bool enabled)
{
    if (enabled == quickActionsEnabled())
        return;
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/enabled"), enabled);
    emit quickActionsChanged();
}

QStringList ApplicationProfiles::quickActions() const
{
    QStringList result;
    const auto saved = m_settings.value(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list")).toStringList();
    for (const auto &savedId : saved) {
        const auto id = savedId == QLatin1String("change.map.orientation") ? QStringLiteral("orientation")
            : savedId == QLatin1String("map.zoom.in") ? QStringLiteral("zoomIn")
            : savedId == QLatin1String("map.zoom.out") ? QStringLiteral("zoomOut") : savedId;
        if (quickActionIds().contains(id) && !result.contains(id))
            result.append(id);
    }
    return result;
}

void ApplicationProfiles::saveQuickActions(const QStringList &actions)
{
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list"), actions);
    emit quickActionsChanged();
}

bool ApplicationProfiles::addQuickAction(const QString &id)
{
    auto actions = quickActions();
    if (!quickActionIds().contains(id) || actions.contains(id))
        return false;
    actions.append(id);
    saveQuickActions(actions);
    return true;
}

bool ApplicationProfiles::removeQuickAction(const QString &id)
{
    auto actions = quickActions();
    if (!actions.removeOne(id))
        return false;
    saveQuickActions(actions);
    return true;
}

bool ApplicationProfiles::moveQuickAction(const QString &id, int offset)
{
    auto actions = quickActions();
    const int from = actions.indexOf(id);
    if (from < 0 || (offset != -1 && offset != 1))
        return false;
    return moveQuickActionTo(id, from + offset);
}

bool ApplicationProfiles::moveQuickActionTo(const QString &id, int index)
{
    auto actions = quickActions();
    const int from = actions.indexOf(id);
    if (from < 0 || index < 0 || index >= actions.size() || from == index)
        return false;
    actions.move(from, index);
    saveQuickActions(actions);
    return true;
}
