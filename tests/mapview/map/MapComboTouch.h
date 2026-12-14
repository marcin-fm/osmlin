#pragma once

#include "mapview/TestSupport.h"

#include <QQuickWindow>
#include <QtTest>

namespace MapComboTouch {

inline auto makeTap(QQuickWindow *window, QPointingDevice *touch, bool wait = true)
{
    return [window, touch, wait](const QString &name) {
        QQuickItem *item = nullptr;
        if (wait) {
            QTRY_VERIFY2((item = MapViewTestSupport::sceneItem(window->contentItem(), name))
                         && item->isVisible(), qPrintable(name));
        } else {
            item = MapViewTestSupport::sceneItem(window->contentItem(), name);
            QVERIFY2(item && item->isVisible(), qPrintable(name));
        }
        const auto point = MapViewTestSupport::sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
}

inline bool select(QQuickWindow *window, QPointingDevice *touch, const QString &choiceName,
                   const QString &optionName, const QVariant &value)
{
    using namespace MapViewTestSupport;
    QQuickItem *choice = nullptr;
    if (!QTest::qWaitFor([&] {
            choice = sceneItem(window->contentItem(), choiceName);
            return choice && choice->isVisible() && choice->isEnabled();
        }))
        return false;
    auto *popup = choice->property("popup").value<QObject *>();
    if (!popup || popup->property("visible").toBool())
        return false;
    const auto tap = [window, touch](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(choice);
    if (!QTest::qWaitFor([&] { return popup->property("opened").toBool(); }))
        return false;
    QQuickItem *option = nullptr;
    if (!QTest::qWaitFor([&] {
            option = sceneItem(window->contentItem(), optionName);
            return option && option->isVisible() && option->isEnabled();
        }))
        return false;
    tap(option);
    return QTest::qWaitFor([&] {
        return !popup->property("visible").toBool() && choice->property("currentValue") == value;
    });
}

}
