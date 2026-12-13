#pragma once

#include <QPointingDevice>
#include <QRect>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QtTest>

namespace MapViewTestSupport {

inline bool swipeDrawerRowIntoView(QQuickWindow *window, QPointingDevice *touch,
                                  QQuickItem *scroll, QQuickItem *row, QString *failure)
{
    const auto fail = [failure](const QString &message) {
        if (failure)
            *failure = message;
        return false;
    };
    if (!window || !touch || !scroll || !row)
        return fail(QStringLiteral("drawer swipe requires a window, touch device, scroll view and row"));

    const auto withinClips = [window](const QQuickItem *item, const QPoint &point) {
        if (!QRect(QPoint(), window->size()).contains(point))
            return false;
        for (auto *parent = item; parent; parent = parent->parentItem()) {
            if (parent->clip() && !parent->contains(parent->mapFromScene(point)))
                return false;
        }
        return true;
    };
    const auto rowInView = [&] {
        const auto center = row->mapToScene(row->boundingRect().center()).toPoint();
        return scroll->contains(scroll->mapFromScene(center)) && withinClips(row, center);
    };

    const auto start = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.8}).toPoint();
    const auto end = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.2}).toPoint();
    if (!withinClips(scroll, start) || !withinClips(scroll, end))
        return fail(QStringLiteral("drawer swipe endpoints are outside the visible clipped area"));

    for (int attempt = 0; attempt < 8 && !rowInView(); ++attempt) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 6; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 6, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        if (!QTest::qWaitFor([scroll] { return !scroll->property("moving").toBool(); }, 5000))
            return fail(QStringLiteral("drawer scroll did not settle after the swipe"));
    }

    if (!rowInView())
        return fail(QStringLiteral("drawer row did not enter the visible clipped area"));
    if (!row->isVisible() || !row->isEnabled())
        return fail(QStringLiteral("drawer row is not visible and enabled"));
    if (!withinClips(row, row->mapToScene(row->boundingRect().center()).toPoint()))
        return fail(QStringLiteral("drawer row center is outside its visible clip"));
    return true;
}

} // namespace MapViewTestSupport
