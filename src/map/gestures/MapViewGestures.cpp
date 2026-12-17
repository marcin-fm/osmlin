#include "map/MapView.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <QtMath>

void MapView::beginGesture(const QPointF &position, bool dragging)
{
    clearRuler();
    pauseAutoZoom();
    m_gestureActive = true;
    m_twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    if (dragging && m_location) {
        const bool wasFollowing = m_location->following();
        m_location->unlink();
        if (m_routePlanner.guiding() && m_routePlanner.autoFollowDelay() > 0
            && (wasFollowing || m_autoFollowTimer.isActive()))
            m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
    }
    m_inputs.append(Input{Input::Begin, position});
    update();
}

void MapView::moveGesture(const QPointF &position, qreal zoomDelta, qreal rotation)
{
    if (m_autoFollowTimer.isActive())
        m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
    m_inputs.append(Input{Input::Move, position, zoomDelta, rotation});
    update();
}

void MapView::moveTwoFingerGesture(const QPointF &firstStart, const QPointF &secondStart,
                                  const QPointF &first, const QPointF &second,
                                  qreal scale, qreal rotation)
{
    const auto anchor = (firstStart + secondStart) / 2;
    const auto previousMode = m_twoFingerMode;
    m_twoFingerMode = TwoFingerGesturePolicy::classify(
        m_twoFingerMode, firstStart, secondStart, first, second);
    if (previousMode == TwoFingerGesturePolicy::Mode::Pending
        && m_twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt) {
        m_gestureElevation = m_elevation;
        m_inputs.append(Input{Input::Begin, anchor});
    }

    const auto secondDelta = second - secondStart;
    if (m_twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt)
        elevateTo(m_gestureElevation + secondDelta.y() / 8, anchor);
    else if (m_twoFingerMode == TwoFingerGesturePolicy::Mode::Transform)
        moveGesture((first + second) / 2, std::clamp<qreal>(1.5 * std::log2(scale), -4, 4), rotation);
}

void MapView::endGesture()
{
    m_manualZoom.start();
    m_gestureActive = false;
    if (m_twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt) {
        m_preferredTilt = m_elevation;
        emit tiltPreferenceChanged();
    }
    m_twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    m_inputs.append(Input{Input::End, {}});
    update();
}

void MapView::elevateTo(float elevation, const std::optional<QPointF> &anchor)
{
    const float angle = std::clamp(elevation, 10.0f, 90.0f);
    if (angle == m_elevation)
        return;
    m_elevation = angle;
    Input input{anchor ? Input::Tilt : Input::Elevate, anchor.value_or(QPointF())};
    input.elevation = angle;
    m_inputs.append(input);
    update();
    emit elevationChanged();
}

void MapView::restoreTilt(float elevation, float preferredTilt)
{
    if (m_gestureActive)
        m_twoFingerMode = TwoFingerGesturePolicy::Mode::Transform;
    m_preferredTilt = std::isfinite(preferredTilt) ? std::clamp(preferredTilt, 10.0f, 90.0f) : 90;
    elevateTo(std::isfinite(elevation) ? elevation : 90);
}

void MapView::toggleTilt()
{
    if (!m_mapAvailable)
        return;
    const float defaultAngle = 90 - (std::clamp(qRound(m_zoom), 3, 17) - 2) * 5;
    const float tiltAngle = m_preferredTilt == 90 ? defaultAngle : m_preferredTilt;
    elevateTo(m_elevation == 90 ? tiltAngle : 90);
    emit tiltPreferenceChanged();
}

void MapView::zoomAt(const QPointF &position, qreal delta)
{
    clearRuler();
    pauseAutoZoom();
    m_inputs.append(Input{Input::Zoom, position, delta});
    update();
}
