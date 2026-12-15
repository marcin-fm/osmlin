#pragma once

#include "mapview/TestSupport.h"

#include <QPointingDevice>
#include <QQuickWindow>
#include <QtTest>

namespace MediaTestSupport {
using namespace MapViewTestSupport;

inline QQuickItem *mediaItem(QQuickWindow *window, const char *name)
{
    return sceneItem(window->contentItem(), QString::fromLatin1(name));
}

inline bool tapMediaControl(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control, bool reveal = false)
{
    if (!control || !control->isVisible())
        return false;
    if (reveal)
        revealControl(control);
    const auto point = sceneCenter(control);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    return true;
}

inline bool tapMediaItem(QQuickWindow *window, QPointingDevice *touch, const char *name)
{
    return tapMediaControl(window, touch, mediaItem(window, name), true);
}

}
