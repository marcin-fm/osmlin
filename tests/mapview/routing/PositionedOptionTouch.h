#pragma once

#include "mapview/CheckedTouch.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

namespace RoutingTestSupport {

template<typename Lookup, typename Position>
bool tapPositionedOption(QQuickWindow *window, QPointingDevice *touch, QQuickItem *flickable,
                         Lookup lookup, Position position, const char *name)
{
    const auto ready = [&] {
        auto *control = lookup(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        position(control);
        QPointF center;
        return CheckedTouch::centerVisibleThroughClips(control, center)
            && flickable->contains(flickable->mapFromScene(center))
            && window->contentItem()->contains(center);
    };
    if (!QTest::qWaitFor(ready, 3000))
        return false;
    auto *control = lookup(name);
    if (!control || !control->isVisible() || !control->isEnabled())
        return false;
    return CheckedTouch::tapControl(window, touch, control);
}

} // namespace RoutingTestSupport
