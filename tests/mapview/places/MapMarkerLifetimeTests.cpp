#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "map/MapView.h"
#include "places/MapMarkers.h"

#include <QSignalSpy>
#include <QTemporaryDir>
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

void MapMarkerTest::notifiesActiveMarkerProperties()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QSignalSpy hasActiveChanged(&markers, &MapMarkers::hasActiveChanged);
    QSignalSpy firstActiveLocationChanged(&markers, &MapMarkers::firstActiveLocationChanged);
    QSignalSpy sideMarkersChanged(&markers, &MapMarkers::sideMarkersChanged);
    QVERIFY(hasActiveChanged.isValid());
    QVERIFY(firstActiveLocationChanged.isValid());
    QVERIFY(sideMarkersChanged.isValid());

    QVERIFY(!markers.hasActive());
    QVERIFY(!markers.firstActiveLocation().isValid());
    QVERIFY(markers.sideMarkers().isEmpty());
    QVERIFY(markers.add(QStringLiteral("Alpha"), {24, 56}));
    QCOMPARE(hasActiveChanged.size(), 1);
    QCOMPARE(firstActiveLocationChanged.size(), 1);
    QCOMPARE(sideMarkersChanged.size(), 1);
    QVERIFY(markers.hasActive());
    QCOMPARE(markers.firstActiveLocation(), QGeoCoordinate(56, 24));
    QCOMPARE(markers.sideMarkers().size(), 1);
    QVERIFY(markers.add(QStringLiteral("Beta"), {25, 57}));
    QCOMPARE(hasActiveChanged.size(), 1);
    QCOMPARE(firstActiveLocationChanged.size(), 2);
    QCOMPARE(sideMarkersChanged.size(), 2);
    QCOMPARE(markers.firstActiveLocation(), QGeoCoordinate(57, 25));
    QCOMPARE(markers.sideMarkers().size(), 2);
    QVERIFY(markers.sortActive(MapMarkers::ByName, {}));
    QCOMPARE(hasActiveChanged.size(), 1);
    QCOMPARE(firstActiveLocationChanged.size(), 3);
    QCOMPARE(sideMarkersChanged.size(), 3);
    QCOMPARE(markers.firstActiveLocation(), QGeoCoordinate(56, 24));
    hasActiveChanged.clear();
    firstActiveLocationChanged.clear();
    sideMarkersChanged.clear();
    QVERIFY(markers.sortActive(MapMarkers::ByName, {}));
    QCOMPARE(hasActiveChanged.size(), 0);
    QCOMPARE(firstActiveLocationChanged.size(), 0);
    QCOMPARE(sideMarkersChanged.size(), 0);
    QVERIFY(markers.remove(1));
    QCOMPARE(hasActiveChanged.size(), 0);
    QCOMPARE(firstActiveLocationChanged.size(), 0);
    QCOMPARE(sideMarkersChanged.size(), 1);
    QCOMPARE(markers.sideMarkers().size(), 1);
    QCOMPARE(markers.firstActiveLocation(), QGeoCoordinate(56, 24));
    QVERIFY(markers.remove(0));
    QCOMPARE(hasActiveChanged.size(), 1);
    QCOMPARE(firstActiveLocationChanged.size(), 1);
    QCOMPARE(sideMarkersChanged.size(), 2);
    QVERIFY(!markers.hasActive());
    QVERIFY(!markers.firstActiveLocation().isValid());
    QVERIFY(markers.sideMarkers().isEmpty());
}

void MapMarkerTest::selectsActiveMarkerRouteLocations()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markers.add(QStringLiteral("Passed"), {5, 15}));
    QVERIFY(markers.add(QStringLiteral("Delta"), {4, 14}));
    QVERIFY(markers.add(QStringLiteral("Charlie"), {3, 13}));
    QVERIFY(markers.add(QStringLiteral("Bravo"), {2, 12}));
    QVERIFY(markers.add(QStringLiteral("Alpha"), {1, 11}));
    QCOMPARE(markers.rowCount(), 5);
    QVERIFY(markers.setPassed(4, true));

    const auto choices = markers.activeRouteChoices();
    QCOMPARE(choices.size(), 4);
    const QStringList names{QStringLiteral("Alpha"), QStringLiteral("Bravo"),
                            QStringLiteral("Charlie"), QStringLiteral("Delta")};
    const QList<QPointF> locations{{1, 11}, {2, 12}, {3, 13}, {4, 14}};
    for (int i = 0; i < choices.size(); ++i) {
        const auto choice = choices.at(i).toMap();
        QCOMPARE(choice.value(QStringLiteral("name")).toString(), names.at(i));
        QCOMPARE(choice.value(QStringLiteral("location")).toPointF(), locations.at(i));
    }

    QCOMPARE(markers.selectedActiveLocations({3, 1, 3, 0}),
             (QList<QPointF>{{1, 11}, {2, 12}, {4, 14}}));
    QVERIFY(markers.selectedActiveLocations({0, -1}).isEmpty());
    QVERIFY(markers.selectedActiveLocations({0, markers.rowCount()}).isEmpty());
    QVERIFY(markers.selectedActiveLocations({0, 4}).isEmpty());
}
