#pragma once

#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest>

inline void checkWidgetDialogGeometry(QQuickWindow *window, QObject *dialog,
                                      const QStringList &labels)
{
    QVERIFY(window && dialog);
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    auto *footer = dialog->property("footer").value<QQuickItem *>();
    QVERIFY(content && content->parentItem() && footer);
    auto *surface = content->parentItem();
    const QSize original = window->size();
    for (const QSize size : {QSize(320, 530), QSize(360, 580), QSize(480, 580), QSize(320, 530)}) {
        window->resize(size);
        QTRY_COMPARE(window->size(), size);
        QTest::qWait(250);
        const QRectF screen(QPointF(0, 0), QSizeF(window->size()));
        const auto bounds = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); };
        QVERIFY(screen.contains(bounds(surface)));
        QVERIFY(screen.contains(bounds(footer)));
        for (const auto &label : labels) {
            QQuickItem *found = nullptr;
            for (auto *button : footer->findChildren<QQuickItem *>()) {
                if (button->isVisible() && button->property("text").toString().remove(QLatin1Char('&')) == label) {
                    found = button;
                    break;
                }
            }
            QVERIFY2(found, qPrintable(label));
            QVERIFY(screen.contains(bounds(found)));
            QVERIFY(bounds(footer).contains(bounds(found)));
        }
    }
    window->resize(original);
    QTRY_COMPARE(window->size(), original);
}
