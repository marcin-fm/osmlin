#include "MapViewTest.h"
#include "AisIntegrationTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/DrawerSwipe.h"
#include "plugins/BundledPlugins.h"
#include "marine/AisReceiver.h"
#include "map/MapView.h"
#include "places/Favorites.h"

#include <QAccessible>
#include <QDateTime>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QPointer>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::aisSettingsKeyboardFocus()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("ais.ini")), QSettings::IniFormat);
    AisReceiver receiver(settings);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testReceiver"), &receiver);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin
        Controls.ApplicationWindow {
            width: 580; height: 258; visible: true
            AisReceiverPage { anchors.fill: parent; receiver: testReceiver; receiverAvailable: true }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *connection = sceneItem(window->contentItem(), QStringLiteral("aisConnection"));
    QVERIFY(connection);
    auto *view = connection->parentItem();
    while (view && !view->property("contentY").isValid()) view = view->parentItem();
    QVERIFY(view);
    const auto owns = [window](QQuickItem *control) {
        for (auto *focus = window->activeFocusItem(); focus; focus = focus->parentItem())
            if (focus == control) return true;
        return false;
    };
    for (const auto size : {QSize(580, 258), QSize(360, 580)}) {
        window->resize(size);
        QTest::qWait(250);
        for (const bool reverse : {false, true}) {
            for (const auto *name : {"aisProtocol", "aisHost", "aisPort", "aisConnection"}) {
                auto *control = sceneItem(window->contentItem(), QString::fromLatin1(name));
                QVERIFY(control);
                for (int i = 0; i < 20 && !owns(control); ++i) {
                    QTest::keyClick(window, reverse ? Qt::Key_Backtab : Qt::Key_Tab,
                                    reverse ? Qt::ShiftModifier : Qt::NoModifier);
                    QTest::qWait(50);
                }
                QVERIFY2(owns(control), name);
                const auto bounds = control->mapRectToItem(view, control->boundingRect());
                QVERIFY2(bounds.top() >= -1 && bounds.bottom() <= view->height() + 1, name);
                QVERIFY(!receiver.enabled());
            }
        }
    }
}

void AisIntegrationTest::showsAisReceiverWithoutPlugins()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("ais.ini")), QSettings::IniFormat);
    AisReceiver receiver(settings);
    receiver.setHost(QStringLiteral("127.0.0.1"));
    QQmlApplicationEngine fallbackEngine;
    fallbackEngine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("aisReceiver"), QVariant::fromValue(&receiver)},
    });
    fallbackEngine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(fallbackEngine.rootObjects().size(), 1);
    auto *fallbackWindow = qobject_cast<QQuickWindow *>(fallbackEngine.rootObjects().first());
    QVERIFY(fallbackWindow);
    QVERIFY(fallbackWindow->property("plugins").isNull());
    QVERIFY(fallbackWindow->property("aisActive").toBool());
    auto *fallbackAction = fallbackWindow->findChild<QObject *>(
        QStringLiteral("aisReceiverAction"));
    QVERIFY(fallbackAction && fallbackAction->property("visible").toBool());
}

void MapViewTest::selectsAisTargetWithTouch()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("ais.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    AisReceiver receiver(settings);
    receiver.setHost(QStringLiteral("127.0.0.1"));
    QByteArray sentence("!AIVDM,1,1,,A,15Muq?P0000G?t@E>4p@0?wT0<0u,0");
    unsigned char checksum = 0;
    for (qsizetype i = 1; i < sentence.size(); ++i)
        checksum ^= sentence.at(i);
    sentence += '*' + QByteArray::number(checksum, 16).rightJustified(2, '0');
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("aisReceiver"), QVariant::fromValue(&receiver)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("aisReceiverAction"));
    QVERIFY(map && action);
    QVERIFY(window->metaObject()->indexOfProperty("aisActive") >= 0);
    QVERIFY(!window->property("aisActive").toBool());
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(!receiver.enabled());
    const auto pluginId = QStringLiteral("osmand.aistracker");
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("aisActive").toBool());
    QTRY_VERIFY(action->property("visible").toBool());
    auto *touch = QTest::createTouchDevice();
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QTRY_VERIFY(menu && menu->isVisible() && menu->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, menu));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *row = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-aisReceiverAction"));
    QVERIFY(row);
    auto *scroll = row->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, row, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(row->isVisible() && row->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(layersReady(window));
    const auto control = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("aisConnection"));
    };
    QTRY_VERIFY(control() && control()->isVisible() && control()->isEnabled());
    const auto accessibleName = [window](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        auto *accessible = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        return accessible ? accessible->text(QAccessible::Name) : QString();
    };
    QCOMPARE(accessibleName("aisProtocol"), QStringLiteral("AIS protocol"));
    QCOMPARE(accessibleName("aisHost"), QStringLiteral("Local bind address"));
    QCOMPARE(accessibleName("aisPort"), QStringLiteral("Port"));
    for (const auto &entry : {qMakePair("aisProtocol", QAccessible::ComboBox),
                              qMakePair("aisHost", QAccessible::EditableText),
                              qMakePair("aisPort", QAccessible::SpinBox)}) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(entry.first));
        auto *accessible = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), entry.second);
    }
    receiver.setProtocol(QStringLiteral("TCP"));
    QTRY_COMPARE(accessibleName("aisHost"), QStringLiteral("Server address"));
    receiver.setProtocol(QStringLiteral("UDP"));
    QTRY_COMPARE(accessibleName("aisHost"), QStringLiteral("Local bind address"));
    saveScreenshot(window, QStringLiteral("phone-ais-receiver-settings.png"));
    window->grabWindow();
    const auto switchCenter = sceneCenter(control());
    QPointer<QQuickItem> connection = control();
    auto *accessibleConnection = QAccessible::queryAccessibleInterface(connection.data());
    QVERIFY(accessibleConnection && accessibleConnection->isValid());
    QCOMPARE(accessibleConnection->text(QAccessible::Name), QStringLiteral("Receive AIS"));
    QCOMPARE(accessibleConnection->role(), QAccessible::CheckBox);
    QVERIFY(!accessibleConnection->state().checked);
    QPointer<QQuickItem> host = sceneItem(window->contentItem(), QStringLiteral("aisHost"));
    QPointer<QQuickItem> port = sceneItem(window->contentItem(), QStringLiteral("aisPort"));
    QVERIFY(host && port);
    for (auto *item : {host.data(), port.data()}) {
        QVERIFY(item->isVisible());
        QVERIFY(item->isEnabled());
        auto *accessible = QAccessible::queryAccessibleInterface(item);
        QVERIFY(accessible);
        QVERIFY(accessible->isValid());
        QVERIFY(!accessible->state().disabled);
    }
    QTest::touchEvent(window, touch).press(0, switchCenter, window);
    QTest::touchEvent(window, touch).release(0, switchCenter, window);
    QTRY_VERIFY(receiver.enabled());
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!window->property("aisActive").toBool());
    QTRY_VERIFY(!receiver.enabled() && !action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(action->property("visible").toBool());
    QVERIFY(!receiver.enabled());
    receiver.setEnabled(true);
    QTRY_VERIFY(receiver.enabled());
    QVERIFY(connection);
    QCOMPARE(control(), connection.data());
    accessibleConnection = QAccessible::queryAccessibleInterface(connection.data());
    QVERIFY(accessibleConnection && accessibleConnection->isValid());
    QVERIFY(accessibleConnection->state().checked);
    QTRY_VERIFY(host && port && !host->isEnabled() && !port->isEnabled());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("aisHost")), host.data());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("aisPort")), port.data());
    for (auto *item : {host.data(), port.data()}) {
        auto *accessible = QAccessible::queryAccessibleInterface(item);
        QVERIFY(accessible);
        QVERIFY(accessible->isValid());
        QVERIFY(accessible->state().disabled);
    }
    receiver.ingest(sentence, QDateTime::currentMSecsSinceEpoch());
    QCOMPARE(receiver.mapTargets().size(), 1);
    const auto target = receiver.mapTargets().first();
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(layers, "clear"));
    QTRY_VERIFY(!control() || !control()->isVisible());
    map->restoreMaps({testMap()}, target.location, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    QSignalSpy selected(map, &MapView::aisTargetSelected);
    const auto center = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("mmsi")), target.details.value(QStringLiteral("mmsi")));
    auto *placePanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QTRY_VERIFY(placePanel && placePanel->isVisible());
    const auto aisDetails = selected.first().at(1).toMap();
    const auto aisName = aisDetails.value(QStringLiteral("name")).toString();
    QCOMPARE(sceneItem(placePanel, QStringLiteral("placeName"))->property("text").toString(),
             aisName.isEmpty()
                 ? QStringLiteral("AIS object with MMSI %1").arg(aisDetails.value(QStringLiteral("mmsi")).toString())
                 : aisName);
    auto expectedDescription = QStringLiteral("MMSI: %1").arg(aisDetails.value(QStringLiteral("mmsi")).toString());
    if (aisDetails.contains(QStringLiteral("speed")))
        expectedDescription += QStringLiteral("\nSpeed: %1 kn").arg(aisDetails.value(QStringLiteral("speed")).toString());
    if (aisDetails.contains(QStringLiteral("course")))
        expectedDescription += QStringLiteral("\nCourse: %1°").arg(aisDetails.value(QStringLiteral("course")).toString());
    QCOMPARE(placePanel->property("detail").toString(), expectedDescription);
    QVERIFY(QMetaObject::invokeMethod(placePanel, "dismiss"));
    QTRY_VERIFY(!placePanel->property("opened").toBool());
    Favorites favorites(directory.filePath(QStringLiteral("ais-overlap.gpx")));
    QVERIFY(favorites.addFavorite(QStringLiteral("Harbor favorite"), QStringLiteral("Marine"), target.location,
                                  {}, {}, {}));
    map->setFavorites(&favorites);
    map->setShowFavorites(true);
    QTest::qWait(1000);
    selected.clear();
    QSignalSpy choices(map, &MapView::multiplePoisSelected);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_COMPARE_WITH_TIMEOUT(choices.size(), 1, 5000);
    const auto candidates = choices.first().first().toList();
    bool foundFavorite = false;
    bool foundAis = false;
    for (const auto &candidate : candidates) {
        const auto value = candidate.toMap();
        foundFavorite |= value.value(QStringLiteral("name")).toString() == QStringLiteral("Harbor favorite")
            && value.value(QStringLiteral("favorite")).toBool();
        foundAis |= value.value(QStringLiteral("category")).toString() == QStringLiteral("AIS target");
    }
    QVERIFY(foundFavorite);
    QVERIFY(foundAis);
    QVERIFY(selected.isEmpty());
    const auto targetLabel = (aisName.isEmpty() ? aisDetails.value(QStringLiteral("mmsi")).toString() : aisName)
        + QStringLiteral(" — AIS target");
    QQuickItem *aisChoice = nullptr;
    QTRY_VERIFY((aisChoice = visibleItemWithText(window, targetLabel)));
    const auto choicePoint = sceneCenter(aisChoice);
    QTest::touchEvent(window, touch).press(0, choicePoint, window);
    QTest::touchEvent(window, touch).release(0, choicePoint, window);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("mmsi")),
             target.details.value(QStringLiteral("mmsi")));
    QTRY_VERIFY(placePanel->property("opened").toBool());
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!receiver.enabled());
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(receiver.mapTargets().isEmpty());
}
