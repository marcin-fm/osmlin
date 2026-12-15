#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "map/MapView.h"
#include "places/MapMarkers.h"

#include <QSignalSpy>
#include <QtTest>

#include <memory>

void MapMarkerTest::tracksMarkerModelLifetime()
{
    MapView map;
    auto former = std::make_unique<MapMarkers>(QString());
    auto current = std::make_unique<MapMarkers>(QString());
    auto *formerPointer = former.get();
    auto *currentPointer = current.get();
    QSignalSpy changed(&map, &MapView::markersChanged);
    QVERIFY(changed.isValid());

    map.setMarkers(formerPointer);
    QCOMPARE(changed.size(), 1);
    map.setMarkers(formerPointer);
    QCOMPARE(changed.size(), 1);

    map.setMarkers(currentPointer);
    QCOMPARE(changed.size(), 2);
    QCOMPARE(map.markers(), currentPointer);

    former.reset();
    QCOMPARE(changed.size(), 2);
    QCOMPARE(map.markers(), currentPointer);

    current.reset();
    QCOMPARE(map.markers(), nullptr);
    QCOMPARE(changed.size(), 3);
}
