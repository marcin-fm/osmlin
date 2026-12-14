#pragma once

#include <QQmlApplicationEngine>
#include <QPointF>
#include <QQuickWindow>
#include <QtTest>
#include <QUrl>
#include <QVariant>

#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"

namespace
{

using namespace MapViewTestSupport;

struct TrackRenderingWindow {
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    void open(Tracks &tracks, const QPointF &center)
    {
        window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                         {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                MainWindowReady::ActiveMaximized);
        QVERIFY(window);
        map = window->findChild<MapView *>();
        QVERIFY(map);
        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, center, 16);
        QTRY_VERIFY(map->mapAvailable());
    }
};

}
