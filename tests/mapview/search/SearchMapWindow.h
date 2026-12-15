#pragma once

#include "map/MapView.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"

#include <QList>
#include <QPointF>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QtTest>

namespace SearchTestSupport {

using MapViewTestSupport::sceneCenter;
using MapViewTestSupport::sceneItem;
using MapViewTestSupport::testMap;

struct SearchMapWindow {
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    void initialize(QVariantMap properties)
    {
        properties.insert(QStringLiteral("width"), 390);
        properties.insert(QStringLiteral("height"), 720);
        engine.setInitialProperties(properties);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        map = window->findChild<MapView *>();
        QVERIFY(map);
    }

    void openWithStartupMap(ApplicationProfiles &profiles)
    {
        initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                    {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    }

    void open(const QUrl &fixtureMap, const QPointF &center,
              ApplicationProfiles *profiles = nullptr)
    {
        QVariantMap properties;
        if (profiles)
            properties.insert(QStringLiteral("profiles"), QVariant::fromValue(profiles));
        initialize(properties);
        if (QTest::currentTestFailed())
            return;
        const QList<QUrl> maps{testMap(), fixtureMap};
        map->restoreMaps(maps, center, 16);
        QTRY_COMPARE(map->openedMaps(), maps);
    }
};

inline void tapSearchItem(QQuickWindow *window, QPointingDevice *touch, const QString &name)
{
    auto *item = sceneItem(window->contentItem(), name);
    QVERIFY(item && item->isVisible());
    const auto position = sceneCenter(item);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
}

} // namespace SearchTestSupport
