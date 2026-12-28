#include "LinkedRoadSpeed.h"

#include <QCoreApplication>
#include <QtConcurrentRun>

#include <cmath>
#include <utility>

LinkedRoadSpeed::LinkedRoadSpeed(Supplier supplier, Lookup lookup)
    : m_supplier(std::move(supplier)), m_lookup(std::move(lookup))
{
    if (auto app = QCoreApplication::instance())
        connect(app, &QCoreApplication::aboutToQuit, this, &LinkedRoadSpeed::stop);
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        if (!m_discard)
            m_road = m_worker.result();
        refresh();
    });
}

LinkedRoadSpeed::~LinkedRoadSpeed()
{
    stop();
    waitForFinished();
}

void LinkedRoadSpeed::stop()
{
    m_stopped = true;
    m_discard = true;
    if (m_progress)
        m_progress->cancelled = true;
}

void LinkedRoadSpeed::waitForFinished()
{
    m_worker.waitForFinished();
}

void LinkedRoadSpeed::setWidgetEnabled(bool enabled)
{
    if (m_widgetEnabled == enabled)
        return;
    m_widgetEnabled = enabled;
    emit widgetEnabledChanged();
    refresh();
}

void LinkedRoadSpeed::reset()
{
    m_discard = true;
    m_road = {};
    m_query = {};
    refresh();
}

void LinkedRoadSpeed::refresh()
{
    if (m_stopped)
        return;
    QString label;
    QString widgetLabel;
    double roadSpeed = 0;
    const auto input = m_supplier();
    const bool useRoad = input.following && (!input.guiding || input.useLinkedRoad);
    const bool showAlert = input.following && input.alwaysShow && !input.guiding;
    if (useRoad && (showAlert || m_widgetEnabled) && !input.publicTransport && !input.maps.isEmpty()) {
        const auto fix = input.fix;
        if (fix.isValid() && !(fix.attribute(QGeoPositionInfo::HorizontalAccuracy) > 50)) {
            const auto coordinate = fix.coordinate();
            const QPointF point(coordinate.longitude(), coordinate.latitude());
            const bool nearLastRequest = m_query.isValid() && m_query.distanceTo(coordinate) < 10;
            const auto distance = m_road.distanceTo(point);
            if (!nearLastRequest && distance > 15 && !m_worker.isRunning()) {
                m_discard = false;
                m_query = coordinate;
                m_progress = std::make_shared<RouteProvider::ApproximationProgress>();
                m_worker.setFuture(QtConcurrent::run(m_lookup, input.maps, point, input.profile, m_progress));
            }
            if (distance < 70) {
                const auto speed = m_road.forBearing(fix.attribute(QGeoPositionInfo::Direction));
                roadSpeed = speed;
                if (speed == 40)
                    label = QCoreApplication::translate("MapView", "No limit");
                else if (speed > 0)
                    label = UnitFormatter::speedLimit(speed, input.speedUnit, true);
            }
        }
    }
    if (!showAlert)
        label.clear();
    if (roadSpeed == 40)
        widgetLabel = QCoreApplication::translate("MapView", "No limit");
    else if (roadSpeed > 0 && std::isfinite(roadSpeed))
        widgetLabel = UnitFormatter::speed(roadSpeed, input.speedUnit, input.fastProfile);
    if (!useRoad && input.guiding) {
        const double speed = input.routeSpeed;
        if (speed == 40)
            widgetLabel = QCoreApplication::translate("MapView", "No limit");
        else if (speed > 0)
            widgetLabel = UnitFormatter::speed(speed, input.speedUnit, input.fastProfile);
    }
    if (label != m_linkedLabel) {
        m_linkedLabel = label;
        emit linkedLabelChanged();
    }
    if (widgetLabel != m_widgetLabel) {
        m_widgetLabel = widgetLabel;
        emit widgetLabelChanged();
    }
}
