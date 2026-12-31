#pragma once

#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"

#include <QQuickWindow>
#include <QtTest>

namespace MapComboTouch {

inline QQuickItem *waitForControl(QQuickWindow *window, const QString &name)
{
    QQuickItem *item = nullptr;
    const bool ready = QTest::qWaitFor([&] {
        item = MapViewTestSupport::sceneItem(window->contentItem(), name);
        return item && item->isVisible() && item->isEnabled();
    });
    return ready ? item : nullptr;
}

inline bool tapConfigurationEntry(QQuickWindow *window, QPointingDevice *touch,
                                  const QString &key, const QString &name)
{
    auto *list = MapViewTestSupport::sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    if (!list)
        return false;
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size() && !entries.at(index).toMap().value(key).toBool())
        ++index;
    // ListView.Center: materialize the delegate, including its expandable children.
    if (index == entries.size()
        || !QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)))
        return false;
    QQuickItem *control = nullptr;
    const bool ready = QTest::qWaitFor([&] {
        control = MapViewTestSupport::sceneItem(list, name);
        QPointF center;
        if (!CheckedTouch::centerVisibleThroughClips(control, center))
            return false;
        const auto bounds = control->mapRectToScene(control->boundingRect());
        return list->mapRectToScene(list->boundingRect()).contains(bounds)
            && window->contentItem()->boundingRect().contains(bounds);
    });
    return ready && CheckedTouch::tapControl(window, touch, control);
}

inline auto makeTap(QQuickWindow *window, QPointingDevice *touch, bool wait = true)
{
    return [window, touch, wait](const QString &name) {
        if (name == QLatin1String("openMapMode"))
            return tapConfigurationEntry(window, touch, QStringLiteral("mapMode"), name);
        if (name == QLatin1String("mapAppearance"))
            return tapConfigurationEntry(window, touch, QStringLiteral("appearance"), name);
        if (name == QLatin1String("terrainOverlay"))
            return tapConfigurationEntry(window, touch, QStringLiteral("terrainOverlay"), name);
        auto *item = wait ? waitForControl(window, name)
                          : MapViewTestSupport::sceneItem(window->contentItem(), name);
        return CheckedTouch::tapControl(window, touch, item);
    };
}

inline bool select(QQuickWindow *window, QPointingDevice *touch, const QString &choiceName,
                   const QString &optionName, const QVariant &value)
{
    auto *choice = waitForControl(window, choiceName);
    if (!choice)
        return false;
    auto *popup = choice->property("popup").value<QObject *>();
    if (!popup || popup->property("visible").toBool())
        return false;
    if (!CheckedTouch::tapControl(window, touch, choice))
        return false;
    if (!QTest::qWaitFor([&] { return popup->property("opened").toBool(); }))
        return false;
    auto *option = waitForControl(window, optionName);
    if (!option || !CheckedTouch::tapControl(window, touch, option))
        return false;
    return QTest::qWaitFor([&] {
        return !popup->property("visible").toBool() && choice->property("currentValue") == value;
    });
}

}
