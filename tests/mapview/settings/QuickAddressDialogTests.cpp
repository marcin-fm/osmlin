#include "MapActionTest.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QJSValue>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest>

#include <memory>

void MapActionTest::quickAddressRequestLifecycle()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Window {
            id: harness
            width: 600; height: 400; visible: true
            property int count: 0
            property var result: null
            property string resultName: ""
            property bool resultEditor: false
            property int lastRequest: 0
            QtObject {
                id: fakeSearch
                signal quickActionAddressReady(int requestId, string address)
                function lookupQuickActionAddress(location, requestId) {
                    harness.lastRequest = requestId
                }
            }
            QuickAddressDialog {
                id: dialog
                search: fakeSearch
                onCompleted: (pending, name, forceEditor) => {
                    harness.result = pending
                    harness.resultName = name
                    harness.resultEditor = forceEditor
                    harness.count++
                }
            }
            function requestA() { dialog.lookup("add.favorite", { category: "A" }, Qt.point(1, 2)) }
            function requestB() { dialog.lookup("add.waypoint", { category: "B" }, Qt.point(3, 4)) }
            function respond(id, address) { fakeSearch.quickActionAddressReady(id, address) }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/QuickAddressTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto request = [&](const char *method) {
        return QMetaObject::invokeMethod(object.get(), method);
    };
    auto respond = [&](int id, const QString &address) {
        return QMetaObject::invokeMethod(object.get(), "respond",
                                        Q_ARG(QVariant, id), Q_ARG(QVariant, address));
    };
    auto click = [&](const char *name) {
        auto *dialog = object->findChild<QObject *>(QStringLiteral("quickAddressDialog"));
        if (!dialog || !QTest::qWaitFor([&] { return dialog->property("opened").toBool(); }))
            return false;
        auto *button = object->findChild<QQuickItem *>(QString::fromLatin1(name));
        if (!button || !button->isVisible() || !button->isEnabled() || button->width() <= 0 || button->height() <= 0)
            return false;
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        return true;
    };

    QVERIFY(request("requestA"));
    const int first = object->property("lastRequest").toInt();
    QVERIFY(request("requestB"));
    const int second = object->property("lastRequest").toInt();
    QVERIFY(second > first);
    QVERIFY(respond(first, QStringLiteral("Late A")));
    QCOMPARE(object->property("count").toInt(), 0);
    QVERIFY(respond(second, QStringLiteral("B address")));
    QCOMPARE(object->property("count").toInt(), 1);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("B address"));
    QVERIFY(!object->property("resultEditor").toBool());
    const auto pending = object->property("result").value<QJSValue>().toVariant().toMap();
    QCOMPARE(pending.value(QStringLiteral("action")).toString(), QStringLiteral("add.waypoint"));
    QCOMPARE(pending.value(QStringLiteral("id")).toInt(), second);
    QCOMPARE(pending.value(QStringLiteral("options")).toMap().value(QStringLiteral("category")).toString(),
             QStringLiteral("B"));
    QCOMPARE(pending.value(QStringLiteral("location")).toPointF(), QPointF(3, 4));
    QVERIFY(respond(second, QStringLiteral("Duplicate")));
    QCOMPARE(object->property("count").toInt(), 1);

    QVERIFY(request("requestA"));
    QVERIFY(click("quickAddressSkip"));
    QTRY_COMPARE(object->property("count").toInt(), 2);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("Favorite"));
    QVERIFY(!object->property("resultEditor").toBool());
    QVERIFY(respond(object->property("lastRequest").toInt(), QStringLiteral("After skip")));
    QCOMPARE(object->property("count").toInt(), 2);

    QVERIFY(request("requestB"));
    QVERIFY(click("quickAddressSkip"));
    QTRY_COMPARE(object->property("count").toInt(), 3);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("Waypoint"));
    QVERIFY(!object->property("resultEditor").toBool());

    QVERIFY(request("requestB"));
    QVERIFY(click("quickAddressEnterName"));
    QTRY_COMPARE(object->property("count").toInt(), 4);
    QCOMPARE(object->property("resultName").toString(), QString());
    QVERIFY(object->property("resultEditor").toBool());
    QVERIFY(respond(object->property("lastRequest").toInt(), QStringLiteral("After enter")));
    QCOMPARE(object->property("count").toInt(), 4);

    QVERIFY(request("requestA"));
    QVERIFY(respond(object->property("lastRequest").toInt(), QString()));
    QCOMPARE(object->property("count").toInt(), 5);
    QCOMPARE(object->property("resultName").toString(), QString());
    QVERIFY(object->property("resultEditor").toBool());
}
