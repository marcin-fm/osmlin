#pragma once

#include "mapview/TestSupport.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

namespace CheckedTouch {

inline bool centerVisibleThroughClips(QQuickItem *control, QPointF &center)
{
    if (!control || !control->isVisible() || !control->isEnabled() ||
        control->width() <= 0 || control->height() <= 0)
        return false;

    center = MapViewTestSupport::sceneCenter(control);
    for (auto *parent = control->parentItem(); parent; parent = parent->parentItem()) {
        if (parent->clip() && !parent->contains(parent->mapFromScene(center)))
            return false;
    }
    return true;
}

inline bool tapControl(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control)
{
    if (!control || !control->isVisible()) {
        qWarning("Cannot tap %s control", control ? "hidden" : "missing");
        return false;
    }
    const auto point = MapViewTestSupport::sceneCenter(control);
    if (!window->contentItem()->contains(point)) {
        qWarning("Cannot tap control '%s': scene point (%d, %d) is outside the window content",
                 qPrintable(control->objectName()), point.x(), point.y());
        return false;
    }
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    return true;
}

} // namespace CheckedTouch
