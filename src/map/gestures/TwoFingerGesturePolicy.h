#pragma once

#include <QPointF>
#include <QtMath>

#include <cmath>

namespace TwoFingerGesturePolicy {

enum class Mode { Pending, Transform, Tilt };

inline Mode classify(Mode mode, const QPointF &firstStart, const QPointF &secondStart,
                    const QPointF &first, const QPointF &second)
{
    if (mode != Mode::Pending)
        return mode;

    const auto firstDelta = first - firstStart;
    const auto secondDelta = second - secondStart;
    const auto initial = secondStart - firstStart;
    const auto current = second - first;
    const auto distance = std::hypot(initial.x(), initial.y());
    if (distance == 0)
        return mode;
    const auto angle = qRadiansToDegrees(std::atan2(initial.y(), initial.x()));
    const auto currentAngle = qRadiansToDegrees(std::atan2(current.y(), current.x()));
    const bool transform = std::abs(std::hypot(current.x(), current.y()) / distance - 1) > 0.04
        || std::abs(std::remainder(currentAngle - angle, 360)) > 4;
    const bool horizontalStart = std::abs(std::remainder(angle, 180)) < 20;
    const bool verticalMotion = std::abs(firstDelta.x()) < 40 && std::abs(secondDelta.x()) < 40
        && std::abs(firstDelta.y()) > 10 && std::abs(secondDelta.y()) > 10
        && firstDelta.y() * secondDelta.y() > 0 && std::abs(secondDelta.y() - firstDelta.y()) < 40;
    if (!transform && horizontalStart && verticalMotion)
        return Mode::Tilt;
    if (transform || !horizontalStart
        || std::abs(firstDelta.x()) >= 40 || std::abs(secondDelta.x()) >= 40)
        return Mode::Transform;
    return mode;
}

} // namespace TwoFingerGesturePolicy
