#pragma once

#include <QQuickItem>
#include <QQuickWindow>

namespace MapViewTestSupport {

template<typename Predicate>
inline QQuickItem *visibleItemMatching(QQuickItem *item, const Predicate &matches)
{
    if (!item || !item->isVisible())
        return nullptr;
    if (matches(item))
        return item;
    for (auto *child : item->childItems()) {
        if (auto *found = visibleItemMatching(child, matches))
            return found;
    }
    return nullptr;
}

inline QQuickItem *desktopDrawerHandle(QQuickWindow *window, const QObject *drawer)
{
    return window ? visibleItemMatching(window->contentItem(), [drawer](const QQuickItem *item) {
        return item->isEnabled()
            && item->property("drawer").value<QObject *>() == drawer
            && item->property("menu").value<QObject *>()
            && item->width() > 0 && item->height() > 0;
    }) : nullptr;
}

inline QQuickItem *desktopDrawerAction(QQuickWindow *window, const QObject *action)
{
    return window ? visibleItemMatching(window->contentItem(), [action](const QQuickItem *item) {
        return item->property("action").value<QObject *>() == action;
    }) : nullptr;
}

} // namespace MapViewTestSupport
