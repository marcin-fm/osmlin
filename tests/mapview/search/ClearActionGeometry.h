#pragma once

#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>

namespace ClearActionGeometry {

inline void tapEdge(QQuickWindow *window, QPointingDevice *touch, QQuickItem *clear, bool right)
{
    QVERIFY(window && touch && clear && clear->isVisible());
    const QPointF local(right ? clear->width() - 2 : 2, clear->height() / 2);
    const auto point = clear->mapToScene(local).toPoint();
    QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(point));
    for (auto *item = window->contentItem(); item;) {
        qInfo() << "edge hit" << right << item << item->objectName() << item->mapFromScene(point);
        item = item->childAt(item->mapFromScene(point).x(), item->mapFromScene(point).y());
    }
    QSignalSpy clicked(clear, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    qInfo() << "edge clicked" << right << clicked.count();
    QCOMPARE(clicked.count(), 1);
}

inline void verify(QQuickWindow *window, QQuickItem *query, QQuickItem *clear, bool embedded, bool rtl)
{
    QVERIFY(window && query && clear);
    QTRY_VERIFY(clear->isVisible());
    const auto clearRect = clear->mapRectToScene(clear->boundingRect());
    // TextInput's boundingRect() is the painted text, not the control's size.
    const auto queryRect = query->mapRectToScene(QRectF(0, 0, query->width(), query->height()));
    const auto paintedText = query->mapRectToScene(query->boundingRect());
    qInfo() << "clear geometry: control" << queryRect << "painted text" << paintedText
            << "button" << clearRect << "direction RTL" << rtl;
    QVERIFY(clearRect.width() >= clearRect.height());
    QVERIFY(clearRect.height() > 0);
    QVERIFY(window->contentItem()->boundingRect().contains(clearRect));
    const auto left = query->property("leftPadding");
    const auto right = query->property("rightPadding");
    QVERIFY(left.isValid() && right.isValid());
    const auto textRect = query->mapRectToScene(
        QRectF(left.toReal(), 0, query->width() - left.toReal() - right.toReal(), query->height()));
    QVERIFY(textRect.width() > 0);
    if (embedded) {
        QVERIFY2(queryRect.contains(clearRect),
                 qPrintable(QStringLiteral("query=%1,%2 %3x%4 clear=%5,%6 %7x%8 rtl=%9")
                     .arg(queryRect.x()).arg(queryRect.y()).arg(queryRect.width()).arg(queryRect.height())
                     .arg(clearRect.x()).arg(clearRect.y()).arg(clearRect.width()).arg(clearRect.height()).arg(rtl)));
        QVERIFY2(rtl ? textRect.left() >= clearRect.right() : textRect.right() <= clearRect.left(),
                 qPrintable(QStringLiteral("text=%1,%2 %3x%4 clear=%5,%6 %7x%8 padding=%9,%10 rtl=%11")
                     .arg(textRect.x()).arg(textRect.y()).arg(textRect.width()).arg(textRect.height())
                     .arg(clearRect.x()).arg(clearRect.y()).arg(clearRect.width()).arg(clearRect.height())
                     .arg(left.toReal()).arg(right.toReal()).arg(rtl)));
    } else {
        QVERIFY(rtl ? clearRect.right() <= queryRect.left() : clearRect.left() >= queryRect.right());
    }
}

inline void verifyInsetAfterClear(QQuickItem *query, QQuickItem *clear, bool rtl)
{
    QVERIFY(query && clear);
    QVERIFY(!clear->isVisible());
    const auto inset = query->property(rtl ? "leftPadding" : "rightPadding").toReal();
    QVERIFY2(inset < clear->width(), qPrintable(QStringLiteral("empty inset=%1 button width=%2").arg(inset).arg(clear->width())));
}

}
