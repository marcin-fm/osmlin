#pragma once

#include "mapview/CheckedTouch.h"

namespace MapViewTestSupport {

inline QQuickItem *trackEntryForFile(QQuickItem *item, const QString &fileName)
{
    if (item->objectName() == QLatin1String("trackEntry") && item->isVisible()
        && item->property("fileName").toString() == fileName)
        return item;
    for (auto *child : item->childItems())
        if (auto *entry = trackEntryForFile(child, fileName))
            return entry;
    return nullptr;
}

inline void openTrackAppearance(QQuickWindow *window, QPointingDevice *touch, const QString &fileName = {})
{
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto selectedEntry = [&]() {
        return fileName.isEmpty() ? item("trackEntry") : trackEntryForFile(window->contentItem(), fileName);
    };
    QTRY_VERIFY(selectedEntry() && selectedEntry()->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *entry = selectedEntry();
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
