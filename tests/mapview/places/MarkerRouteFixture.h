#pragma once

#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "routing/RouteProvider.h"

#include <QtTest>

inline void prepareMarkerItinerary(MapMarkers &markers, const QUrl &fixture,
                                   QPointF start, QPointF end, QPointF &middle)
{
    const auto direct = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
    QVERIFY2(direct.error.isEmpty(), qPrintable(direct.error));
    QVERIFY(direct.points.size() >= 3);
    middle = direct.points.at(direct.points.size() / 2);
    QVERIFY(markers.add(QStringLiteral("Destination"), end));
    QVERIFY(markers.add(QStringLiteral("Intermediate"), middle));
    QVERIFY(markers.add(QStringLiteral("Start"), start));
    QVERIFY(markers.add(QStringLiteral("Passed marker"), {24.15, 56.96}));
    QVERIFY(markers.setPassed(0, true));
}

inline void checkMarkerRoutePreconditions(MapView *map, const QUrl &fixture, QPointF start)
{
    QVERIFY(!map->routeThroughMarkers({0, 1}, false, false).isEmpty());
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QVERIFY(!map->routeThroughMarkers({0, 3}, false, false).isEmpty());
    QVERIFY(!map->routeThroughMarkers({0}, false, true).isEmpty());
    QVERIFY(!map->routeThroughMarkers({1}, true, false).isEmpty());
}
