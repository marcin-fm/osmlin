#include "map/MapView.h"
#include "location/MapLocation.h"
#include "map/routing/LinkedRoadSpeed.h"

void MapView::initializeLinkedRoadSpeed()
{
    m_linkedRoadSpeed = std::make_unique<LinkedRoadSpeed>([this] {
        const auto navigation = m_routePlanner.navigation();
        LinkedRoadSpeed::Inputs input;
        input.maps = m_openedMaps;
        input.following = m_location && m_location->following();
        if (m_location)
            input.fix = m_location->fix();
        input.guiding = m_routePlanner.guiding();
        input.publicTransport = m_routePlanner.publicTransport();
        input.alwaysShow = m_routePlanner.alwaysShowSpeedLimit();
        input.useLinkedRoad = navigation.value(QStringLiteral("maximumSpeedUseLinkedRoad")).toBool();
        input.routeSpeed = navigation.value(QStringLiteral("maximumSpeed")).toDouble();
        input.profile = m_routePlanner.profile();
        input.speedUnit = m_routePlanner.speedUnit();
        input.fastProfile = m_routePlanner.fastProfile();
        return input;
    });
    connect(m_linkedRoadSpeed.get(), &LinkedRoadSpeed::linkedLabelChanged, this, &MapView::linkedSpeedLimitChanged);
    connect(m_linkedRoadSpeed.get(), &LinkedRoadSpeed::widgetLabelChanged, this, &MapView::maximumSpeedWidgetChanged);
    connect(m_linkedRoadSpeed.get(), &LinkedRoadSpeed::widgetEnabledChanged, this, &MapView::maximumSpeedWidgetEnabledChanged);
}

QString MapView::linkedSpeedLimit() const
{
    return m_linkedRoadSpeed->linkedLabel();
}

bool MapView::maximumSpeedWidgetEnabled() const
{
    return m_linkedRoadSpeed->widgetEnabled();
}

QString MapView::maximumSpeedWidget() const
{
    return m_linkedRoadSpeed->widgetLabel();
}

void MapView::setMaximumSpeedWidgetEnabled(bool enabled)
{
    m_linkedRoadSpeed->setWidgetEnabled(enabled);
}
