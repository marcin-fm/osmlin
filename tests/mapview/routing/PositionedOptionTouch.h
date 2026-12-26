#pragma once

#include "mapview/CheckedTouch.h"

#include <QDeadlineTimer>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

namespace RoutingTestSupport {

// Expanding traffic warnings reveals several switches in the ListView header
// together. Visibility alone does not establish that the camera row has moved
// below the traffic row. Only sample geometry here; the caller taps once.
inline QQuickItem *waitForCameraRow(QQuickWindow *window, QQuickItem *flickable)
{
    using namespace MapViewTestSupport;
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    QDeadlineTimer deadline(3000);
    QPointer<QQuickItem> previous;
    QRectF previousRect;
    while (!deadline.hasExpired()) {
        auto *camera = sceneItem(flickable, QStringLiteral("visibleRouteAlarm-cameras"));
        auto *traffic = sceneItem(flickable, QStringLiteral("visibleRouteAlarm-traffic"));
        QPointF center;
        if (camera && traffic && traffic->isVisible() && traffic->height() > 0) {
            revealControl(camera);
            const auto rect = camera->mapRectToScene(camera->boundingRect());
            const auto above = traffic->mapRectToScene(traffic->boundingRect());
            if (previous == camera && previousRect == rect && rect.top() >= above.bottom()
                && !flickable->property("moving").toBool()
                && CheckedTouch::centerVisibleThroughClips(camera, center)
                && flickable->contains(flickable->mapFromScene(center))
                && window->contentItem()->contains(center))
                return camera;
            previous = camera;
            previousRect = rect;
        } else {
            previous.clear();
        }
        window->update();
        if (!frame.wait(int(deadline.remainingTime())))
            break;
    }
    return nullptr;
}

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
