#pragma once

#include "mapview/CheckedTouch.h"

namespace MapViewTestSupport {

inline void openTrackAppearance(QQuickWindow *window, QPointingDevice *touch)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *entry = item("trackEntry");
    QVERIFY(entry && entry->isVisible());
    const auto point = entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(CheckedTouch::tapControl(window, touch, item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
}

} // namespace MapViewTestSupport
