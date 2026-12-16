#include "map/MapView.h"

#include "routing/RouteProvider.h"
#include "settings/UnitFormatter.h"

#include <QGeoPositionInfo>
#include <QtConcurrentRun>

#include <cmath>

QString MapView::linkedSpeedLimit() const
{
    return m_linkedSpeedLimit;
}

void MapView::setMaximumSpeedWidgetEnabled(bool enabled)
{
    if (m_maximumSpeedWidgetEnabled == enabled)
        return;
    m_maximumSpeedWidgetEnabled = enabled;
    emit maximumSpeedWidgetEnabledChanged();
    refreshLinkedSpeedLimit();
}

void MapView::resetLinkedRoad()
{
    m_discardLinkedRoad = true;
    m_linkedRoad = {};
    m_linkedRoadQuery = {};
    refreshLinkedSpeedLimit();
}

void MapView::refreshLinkedSpeedLimit()
{
    QString label;
    QString widgetLabel;
    double roadSpeed = 0;
    const auto navigation = m_routePlanner.navigation();
    const bool following = m_location && m_location->following();
    const bool useRoad = following && (!m_routePlanner.guiding()
        || navigation.value(QStringLiteral("maximumSpeedUseLinkedRoad")).toBool());
    const bool showAlert = following && m_routePlanner.alwaysShowSpeedLimit() && !m_routePlanner.guiding();
    if (useRoad && (showAlert || m_maximumSpeedWidgetEnabled)
        && !m_routePlanner.publicTransport() && !m_openedMaps.isEmpty()) {
        const auto fix = m_location->fix();
        if (fix.isValid() && !(fix.attribute(QGeoPositionInfo::HorizontalAccuracy) > 50)) {
            const auto coordinate = fix.coordinate();
            const QPointF point(coordinate.longitude(), coordinate.latitude());
            const bool nearLastRequest = m_linkedRoadQuery.isValid() && m_linkedRoadQuery.distanceTo(coordinate) < 10;
            const auto distance = m_linkedRoad.distanceTo(point);
            if (!nearLastRequest && distance > 15 && !m_linkedRoadWorker.isRunning()) {
                m_discardLinkedRoad = false;
                m_linkedRoadQuery = coordinate;
                m_linkedRoadWorker.setFuture(QtConcurrent::run(RouteProvider::nearbyRoadSpeed,
                                                             m_openedMaps, point, m_routePlanner.profile()));
            }
            if (distance < 70) {
                const auto speed = m_linkedRoad.forBearing(fix.attribute(QGeoPositionInfo::Direction));
                roadSpeed = speed;
                if (speed == 40)
                    label = tr("No limit");
                else if (speed > 0)
                    label = UnitFormatter::speedLimit(speed, m_routePlanner.speedUnit(), true);
            }
        }
    }
    if (!showAlert)
        label.clear();
    if (roadSpeed == 40)
        widgetLabel = tr("No limit");
    else if (roadSpeed > 0 && std::isfinite(roadSpeed))
        widgetLabel = UnitFormatter::speed(roadSpeed, m_routePlanner.speedUnit(), m_routePlanner.fastProfile());
    if (!useRoad && m_routePlanner.guiding()) {
        const double speed = navigation.value(QStringLiteral("maximumSpeed")).toDouble();
        if (speed == 40)
            widgetLabel = tr("No limit");
        else if (speed > 0)
            widgetLabel = UnitFormatter::speed(speed, m_routePlanner.speedUnit(), m_routePlanner.fastProfile());
    }
    if (label != m_linkedSpeedLimit) {
        m_linkedSpeedLimit = label;
        emit linkedSpeedLimitChanged();
    }
    if (widgetLabel != m_maximumSpeedWidget) {
        m_maximumSpeedWidget = widgetLabel;
        emit maximumSpeedWidgetChanged();
    }
}
