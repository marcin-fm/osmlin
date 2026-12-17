#include "MapViewTest.h"

#include "routing/RouteProvider.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::editsRouteStopDraft()
{
    const QPointF start(0, 0), early(1, 0), late(3, 0), destination(2, 0);
    const QPointF last(4, 0), final(5, 0);
    RoutePlanner draft;
    draft.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(draft.beginThrough({start, early, late, destination}));
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    QSignalSpy selectedTargets(&draft, &RoutePlanner::navigationTargetSelected);
    const auto originalRoute = draft.points();
    draft.beginStopEdit();
    QVERIFY(draft.insertStop(last, 1, QStringLiteral("Discarded stop")));
    draft.moveStop(2, 0);
    draft.removeStop(1);
    QCOMPARE(draft.draftStops(), (QList<QPointF>{last, late}));
    QCOMPARE(draft.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(draft.points(), originalRoute);
    draft.cancelStopEdit();
    QVERIFY(selectedTargets.isEmpty());
    QCOMPARE(draft.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(draft.points(), originalRoute);

    draft.beginStopEdit();
    QVERIFY(draft.insertStop(last, 1, QStringLiteral("Removed address"), true));
    draft.removeStop(2);
    QVERIFY(draft.insertStop(last, 1));
    draft.moveStop(2, 0);
    draft.removeStop(1);
    QVERIFY(draft.insertStop(final, 2));
    QCOMPARE(draft.points(), originalRoute);
    QVERIFY(draft.applyStopEdit());
    QCOMPARE(selectedTargets.size(), 2);
    QCOMPARE(selectedTargets.at(0), (QList<QVariant>{final, QString{}, false}));
    QCOMPARE(selectedTargets.at(1), (QList<QVariant>{last, QString{}, false}));
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    QCOMPARE(draft.points().first(), start);
    QCOMPARE(draft.points().last(), final);

    // A replacement destination can coincide with a newly added stop.
    // Their independently selected address metadata must remain distinct.
    RoutePlanner coincident;
    coincident.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(coincident.beginThrough({start, destination}));
    QTRY_COMPARE(coincident.state(), RoutePlanner::Ready);
    QSignalSpy coincidentTargets(&coincident, &RoutePlanner::navigationTargetSelected);
    coincident.beginStopEdit();
    QVERIFY(coincident.insertStop(last, 1, QStringLiteral("Address stop"), true));
    QVERIFY(coincident.replaceDraftEndpoint(last, false, QStringLiteral("Coordinate destination"), false));
    QVERIFY(coincident.applyStopEdit());
    QCOMPARE(coincidentTargets.size(), 2);
    QCOMPARE(coincidentTargets.at(0), (QList<QVariant>{last, QStringLiteral("Coordinate destination"), false}));
    QCOMPARE(coincidentTargets.at(1), (QList<QVariant>{last, QStringLiteral("Address stop"), true}));

    draft.beginStopEdit();
    draft.removeStop(0);
    QVERIFY(draft.quickActionPoint(QPointF(6, 0), 0));
    QVERIFY(!draft.applyStopEdit());
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));
    draft.cancelStopEdit();
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    draft.beginStopEdit();
    draft.removeStop(0);
    QVERIFY(draft.quickActionPoint(QPointF(7, 0), 1));
    QVERIFY(!draft.applyStopEdit());
    draft.cancelStopEdit();
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));
}

void MapViewTest::findsOptimalRouteStopOrder()
{
    // This ordering is a 2-opt local minimum but not the shortest fixed-end path.
    RoutePlanner optimum;
    optimum.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(optimum.beginThrough({{0, 0}, {3, 2}, {9, 2}, {6, 1}, {2, 6}, {5, 2}, {9, 9}}));
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    optimum.beginStopEdit();
    optimum.sortStopsByDistance();
    QCOMPARE(optimum.draftStops(), (QList<QPointF>{{2, 6}, {3, 2}, {5, 2}, {6, 1}, {9, 2}}));
    QCOMPARE(optimum.stops(), (QList<QPointF>{{3, 2}, {9, 2}, {6, 1}, {2, 6}, {5, 2}}));
    QVERIFY(optimum.applyStopEdit());
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    QCOMPARE(optimum.points().last(), QPointF(9, 9));

    // Replacing an endpoint with an existing intermediate must not delete it.
    QVERIFY(optimum.quickActionPoint(QPointF(3, 2), 1));
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    QCOMPARE(optimum.stops(), (QList<QPointF>{{2, 6}, {3, 2}, {5, 2}, {6, 1}, {9, 2}}));
}


void MapViewTest::editsRouteStopsAndQuickActions()
{
    const QPointF start(0, 0), early(1, 0), late(3, 0), destination(2, 0);
    RoutePlanner inserted;
    inserted.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(inserted.beginThrough({start, late, destination}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QVERIFY(inserted.insertStop(early, 0));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), destination);
    const QPointF last(4, 0), final(5, 0);
    QVERIFY(inserted.insertStop(last, 1));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late, last}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), destination);
    QVERIFY(!inserted.insertStop(last, 0));
    QVERIFY(!inserted.insertStop(QPointF(0, 91), 0));
    QVERIFY(!inserted.insertStop(final, 3));
    QVERIFY(inserted.insertStop(final, 2));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late, last, destination}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), final);
    inserted.startGuidance();
    QVERIFY(inserted.guiding());
    QVERIFY(!inserted.insertStop(QPointF(6, 0), 0));
    QCOMPARE(inserted.points().last(), final);
    inserted.pauseGuidance();
    QVERIFY(inserted.guidancePaused());
    const auto pausedStops = inserted.stops();
    const auto pausedPoints = inserted.points();
    QVERIFY(!inserted.insertStop(QPointF(6, 0), 0));
    inserted.moveStop(0, 1);
    inserted.removeStop(0);
    inserted.sortStopsByDistance(QGeoCoordinate(0, 8));
    QCOMPARE(inserted.stops(), pausedStops);
    QCOMPARE(inserted.points(), pausedPoints);
    QVERIFY(inserted.guidancePaused());
    inserted.stopGuidance();
    inserted.removeStop(0);
    QCOMPARE(inserted.stops().size(), pausedStops.size() - 1);

    RoutePlanner quick;
    quick.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(quick.quickActionPoint(start, 0));
    QCOMPARE(quick.state(), RoutePlanner::PickDestination);
    quick.choosePoint(destination);
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QVERIFY(quick.quickActionPoint(early, 3));
    QCOMPARE(quick.stops(), (QList<QPointF>{early}));
    QVERIFY(quick.quickActionPoint(final, 2));
    QCOMPARE(quick.stops(), (QList<QPointF>{early, destination}));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), final);
    QVERIFY(quick.quickActionPoint(last, 1));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), last);
    QVERIFY(quick.quickActionPoint(QPointF(6, 0), 0));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().first(), QPointF(6, 0));
    QVERIFY(!quick.quickActionPoint(QPointF(0, 91), 1));
    QVERIFY(quick.quickActionPoint(early, 1));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), early);
    QCOMPARE(quick.stops(), (QList<QPointF>{early, destination}));

    QTemporaryDir quickDirectory;
    QVERIFY(quickDirectory.isValid());
    QSettings quickSettings(quickDirectory.filePath(QStringLiteral("guidance-actions.ini")), QSettings::IniFormat);
    RoutePlanner activeQuick;
    activeQuick.setSettings(quickSettings);
    activeQuick.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(activeQuick.beginThrough({start, early, destination}));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    activeQuick.startGuidance();
    QVERIFY(!activeQuick.quickActionPoint(last, 1)); // A current fix is required.
    const QGeoPositionInfo quickFix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    activeQuick.updatePosition(quickFix);
    QVERIFY(activeQuick.quickActionPoint(last, 1));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guiding());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(early.y(), early.x()));
    QCOMPARE(quickSettings.value(QStringLiteral("navigation/activeRoute")).toMap()
                 .value(QStringLiteral("destination")).toPointF(), last);
    QVERIFY(activeQuick.quickActionRemoveNext());
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guiding());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(last.y(), last.x()));
    activeQuick.pauseGuidance();
    QVERIFY(activeQuick.quickActionPoint(final, 3));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guidancePaused());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(final.y(), final.x()));
    QVERIFY(activeQuick.quickActionRemoveNext());
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guidancePaused());
    QVERIFY(activeQuick.quickActionRemoveNext());
    QVERIFY(activeQuick.arrivalPending());
}
