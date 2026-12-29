#include "MapViewTest.h"
#include "RoutePlannerPublicationTest.h"

#include "mapview/TestSupport.h"
#include "routing/RouteProvider.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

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
    QSignalSpy draftStopsChanged(&draft, &RoutePlanner::draftStopsChanged);
    QVERIFY(!draft.insertStop(destination, 1));
    QVERIFY(!draft.insertStop(QPointF(181, 0), 1));
    QVERIFY(!draft.replaceDraftEndpoint(QPointF(0, 91), false));
    QCOMPARE(draftStopsChanged.size(), 0);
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
    QCOMPARE(draft.draftStopName(last), QStringLiteral("Removed address"));
    draft.removeStop(2);
    QVERIFY(draft.insertStop(last, 1));
    QVERIFY(draft.draftStopName(last).isEmpty());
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
    const QPointF first(1, 0), second(2, 0), unnamed(3, 0);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, QPointF(5, 0)}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.beginStopEdit();
    QVERIFY(planner.insertStop(first, 1, QStringLiteral("Restaurant")));
    QVERIFY(planner.insertStop(second, 1, QStringLiteral("Cafe")));
    QVERIFY(planner.insertStop(unnamed, 1));
    QCOMPARE(planner.draftStopName(first), QStringLiteral("Restaurant"));
    QCOMPARE(planner.draftStopName(second), QStringLiteral("Cafe"));
    QVERIFY(planner.draftStopName(unnamed).isEmpty());
    planner.moveStop(1, 0);
    QCOMPARE(planner.draftStops(), (QList<QPointF>{second, first, unnamed}));
    QVERIFY(planner.applyStopEdit());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.beginStopEdit();
    QCOMPARE(planner.draftStopName(first), QStringLiteral("Restaurant"));
    QCOMPARE(planner.draftStopName(second), QStringLiteral("Cafe"));
    planner.removeStop(0);
    QVERIFY(planner.insertStop(second, 1));
    QVERIFY(planner.draftStopName(second).isEmpty());
    QVERIFY(planner.applyStopEdit());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.beginStopEdit();
    QCOMPARE(planner.draftStopName(first), QStringLiteral("Restaurant"));
    QVERIFY(planner.draftStopName(second).isEmpty());
    planner.removeStop(0);
    QVERIFY(planner.insertStop(first, 0, QStringLiteral("New restaurant")));
    QCOMPARE(planner.draftStopName(first), QStringLiteral("New restaurant"));
    QVERIFY(planner.applyStopEdit());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(planner.beginThrough({start, first, QPointF(5, 0)}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.beginStopEdit();
    QVERIFY(planner.draftStopName(first).isEmpty());
}

void RoutePlannerPublicationTest::selectsCoincidentStopAndDestination()
{
    const QPointF start(0, 0), destination(2, 0), last(4, 0);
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
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationClear()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);

    RoutePlanner cleared;
    cleared.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(cleared.quickActionPoint(start, 0));
    QStringList clearedOrder;
    QSignalSpy clearedNext(&cleared, &RoutePlanner::nextTargetChanged);
    int nestedClearNextCount = 0;
    connect(&cleared, &RoutePlanner::navigationTargetSelected, &cleared,
            [&](const QPointF &, const QString &, bool) {
        clearedOrder.append(QStringLiteral("selected"));
        cleared.clear();
        nestedClearNextCount = clearedNext.size();
    });
    cleared.choosePoint(destination);
    QCOMPARE(clearedOrder, (QStringList{QStringLiteral("selected")}));
    QVERIFY(nestedClearNextCount > 0);
    QCOMPARE(clearedNext.size(), nestedClearNextCount);
    QCOMPARE(cleared.state(), RoutePlanner::Idle);
    QVERIFY(!cleared.hasDestination());
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationReplacementAndIteration()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    QList<QPointF> published;
    bool replacementStarted = false;
    RoutePlanner replaced;
    replaced.setProfile(RouteProvider::aircraftProfile);
    connect(&replaced, &RoutePlanner::navigationTargetSelected, &replaced,
            [&](const QPointF &point, const QString &, bool) {
        published.append(point);
        if (point == first && !replacementStarted) {
            replacementStarted = true;
            QVERIFY(replaced.beginThrough({{10, 0}, {11, 0}}));
        }
    });
    QVERIFY(replaced.beginThrough({start, first, second, destination}));
    QCOMPARE(published, (QList<QPointF>{destination, first, {11, 0}}));
    QCOMPARE(replaced.stops(), QList<QPointF>{});
    QTRY_COMPARE(replaced.state(), RoutePlanner::Ready);
    QCOMPARE(replaced.points().first(), QPointF(10, 0));
    QCOMPARE(replaced.points().last(), QPointF(11, 0));
}

void RoutePlannerPublicationTest::movesStopsDuringTargetPublication()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    const auto baseRoute = RouteProvider::calculate({map}, mappedStart, mappedEnd, QStringLiteral("car"));
    QVERIFY2(baseRoute.error.isEmpty(), qPrintable(baseRoute.error));
    const auto firstStop = baseRoute.points.at(baseRoute.points.size() / 3);
    const auto secondStop = baseRoute.points.at(baseRoute.points.size() * 2 / 3);
    QStringList moveOrder;
    QStringList movedStates;
    bool movedInsidePublication = false;
    RoutePlanner moved;
    moved.setMaps({map});
    moved.setProfile(QStringLiteral("car"));
    QSignalSpy movedStopsChanged(&moved, &RoutePlanner::stopsChanged);
    QSignalSpy movedSuccesses(&moved, &RoutePlanner::routeCalculationSucceeded);
    connect(&moved, &RoutePlanner::stateChanged, &moved, [&] {
        movedStates.append(moved.state() == RoutePlanner::Calculating
                               ? QStringLiteral("calculating")
                               : moved.state() == RoutePlanner::Ready
                                   ? QStringLiteral("ready")
                                   : QStringLiteral("other"));
    });
    connect(&moved, &RoutePlanner::navigationTargetSelected, &moved,
            [&](const QPointF &point, const QString &, bool) {
            moveOrder.append(point == mappedEnd ? QStringLiteral("end")
                                                   : QStringLiteral("stop:%1").arg(point.x()));
        if (point == mappedEnd && !movedInsidePublication) {
            movedInsidePublication = true;
            moved.moveStop(0, 1);
        }
    });
    connect(&moved, &RoutePlanner::stopsChanged, &moved,
            [&] {
        moveOrder.append(QStringLiteral("stopsChanged:%1,%2")
                             .arg(moved.stops().at(0).x())
                             .arg(moved.stops().at(1).x()));
    });
    QVERIFY(moved.beginThrough({mappedStart, firstStop, secondStop, mappedEnd}));
    QCOMPARE(moveOrder, (QStringList{QStringLiteral("end"),
                                     QStringLiteral("stopsChanged:%1,%2").arg(secondStop.x()).arg(firstStop.x())}));
    QCOMPARE(movedStopsChanged.size(), 1);
    QCOMPARE(moved.stops(), (QList<QPointF>{secondStop, firstStop}));
    QTRY_COMPARE(moved.state(), RoutePlanner::Ready);
    QCOMPARE(movedStates, (QStringList{QStringLiteral("calculating"), QStringLiteral("ready")}));
    QCOMPARE(movedSuccesses.size(), 1);
    QVERIFY(QGeoCoordinate(moved.points().first().y(), moved.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(moved.points().last().y(), moved.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationInsertClear()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    RoutePlanner insertionCleared;
    insertionCleared.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(insertionCleared.beginThrough({start, destination}));
    QTRY_COMPARE(insertionCleared.state(), RoutePlanner::Ready);
    QStringList insertionOrder;
    QSignalSpy insertionStops(&insertionCleared, &RoutePlanner::stopsChanged);
    QSignalSpy insertionNext(&insertionCleared, &RoutePlanner::nextTargetChanged);
    int nestedClearStopsCount = 0;
    int nestedClearNextCount = 0;
    connect(&insertionCleared, &RoutePlanner::navigationTargetSelected, &insertionCleared,
            [&](const QPointF &, const QString &, bool) {
        insertionOrder.append(QStringLiteral("selected"));
        insertionCleared.clear();
        nestedClearStopsCount = insertionStops.size();
        nestedClearNextCount = insertionNext.size();
    });
    QVERIFY(insertionCleared.insertStop(first, 1));
    QCOMPARE(insertionOrder, (QStringList{QStringLiteral("selected")}));
    QCOMPARE(nestedClearStopsCount, 1);
    QCOMPARE(insertionStops.size(), nestedClearStopsCount);
    QVERIFY(nestedClearNextCount > 0);
    QCOMPARE(insertionNext.size(), nestedClearNextCount);
    QCOMPARE(insertionCleared.state(), RoutePlanner::Idle);
    QVERIFY(insertionCleared.stops().isEmpty());
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationInsertReplacement()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    RoutePlanner insertionReplaced;
    insertionReplaced.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(insertionReplaced.beginThrough({start, destination}));
    QTRY_COMPARE(insertionReplaced.state(), RoutePlanner::Ready);
    QStringList replacementOrder;
    bool replacementStarted = false;
    connect(&insertionReplaced, &RoutePlanner::navigationTargetSelected, &insertionReplaced,
            [&](const QPointF &point, const QString &, bool) {
        replacementOrder.append(point == first ? QStringLiteral("inserted") : QStringLiteral("replacement"));
        if (point == first && !replacementStarted) {
            replacementStarted = true;
            QVERIFY(insertionReplaced.beginThrough({{10, 0}, {10.5, 0}, {11, 0}}));
        }
    });
    connect(&insertionReplaced, &RoutePlanner::stopsChanged, &insertionReplaced,
            [&] { replacementOrder.append(QStringLiteral("stopsChanged")); });
    QVERIFY(insertionReplaced.insertStop(first, 1));
    QCOMPARE(replacementOrder, (QStringList{QStringLiteral("inserted"),
                                            QStringLiteral("stopsChanged"),
                                            QStringLiteral("replacement"),
                                            QStringLiteral("replacement"),
                                            QStringLiteral("stopsChanged")}));
    QTRY_COMPARE(insertionReplaced.state(), RoutePlanner::Ready);
    QCOMPARE(insertionReplaced.stops(), (QList<QPointF>{{10.5, 0}}));
    QCOMPARE(insertionReplaced.points().first(), QPointF(10, 0));
    QCOMPARE(insertionReplaced.points().last(), QPointF(11, 0));
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationApplyClear()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    RoutePlanner edited;
    edited.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(edited.beginThrough({start, first, destination}));
    QTRY_COMPARE(edited.state(), RoutePlanner::Ready);
    edited.beginStopEdit();
    QVERIFY(edited.insertStop(second, 1));
    QStringList editOrder;
    QSignalSpy editedStops(&edited, &RoutePlanner::stopsChanged);
    int nestedClearStopsCount = 0;
    connect(&edited, &RoutePlanner::navigationTargetSelected, &edited,
            [&](const QPointF &, const QString &, bool) {
        editOrder.append(QStringLiteral("selected"));
        edited.clear();
        nestedClearStopsCount = editedStops.size();
    });
    QVERIFY(edited.applyStopEdit());
    QCOMPARE(editOrder, (QStringList{QStringLiteral("selected")}));
    QCOMPARE(nestedClearStopsCount, 1);
    QCOMPARE(editedStops.size(), nestedClearStopsCount);
    QCOMPARE(edited.state(), RoutePlanner::Idle);
    QVERIFY(edited.stops().isEmpty());
}

namespace
{
struct TransitFallback
{
    const QUrl transitMap = testMap();
    const QPointF coveredStart{24.159547, 56.92607};
    const QPointF coveredEnd{24.169659, 56.923128};
    QPointF transitStop;
    RouteProvider::Route expectedTransitRoute;

    void prepare()
    {
        const auto directCarRoute = RouteProvider::calculate(
            {transitMap}, coveredStart, coveredEnd, QStringLiteral("car"));
        QVERIFY2(directCarRoute.error.isEmpty(), qPrintable(directCarRoute.error));
        QVERIFY(directCarRoute.points.size() > 2);
        transitStop = directCarRoute.points.at(directCarRoute.points.size() / 2);
        expectedTransitRoute = RouteProvider::calculate(
            {transitMap}, coveredStart, coveredEnd, QStringLiteral("car"), {transitStop});
        QVERIFY2(expectedTransitRoute.error.isEmpty(), qPrintable(expectedTransitRoute.error));
        QCOMPARE(expectedTransitRoute.stopIndices.size(), 1);
        QCOMPARE(expectedTransitRoute.points.at(expectedTransitRoute.stopIndices.first()), transitStop);
    }
};
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationTransitProfile()
{
    TransitFallback route;
    route.prepare();
    if (QTest::currentTestFailed())
        return;
    RoutePlanner transit;
    transit.setMaps({route.transitMap});
    transit.setProfile(RouteProvider::transitProfile);
    QVERIFY(transit.beginThrough({route.coveredStart, route.transitStop, route.coveredEnd}));
    QCOMPARE(transit.profile(), QStringLiteral("car"));
    QTRY_COMPARE(transit.state(), RoutePlanner::Ready);
    QCOMPARE(transit.stops(), (QList<QPointF>{route.transitStop}));
    QCOMPARE(transit.points(), route.expectedTransitRoute.points);
}

void RoutePlannerPublicationTest::replaceFallbackProfileDuringPublication()
{
    TransitFallback route;
    route.prepare();
    if (QTest::currentTestFailed())
        return;
    RoutePlanner transitProfileReplaced;
    transitProfileReplaced.setMaps({route.transitMap});
    transitProfileReplaced.setProfile(RouteProvider::transitProfile);
    QStringList transitProfileOrder;
    connect(&transitProfileReplaced, &RoutePlanner::profileChanged, &transitProfileReplaced, [&] {
        transitProfileOrder.append(transitProfileReplaced.profile());
        if (transitProfileReplaced.profile() == QStringLiteral("car"))
            transitProfileReplaced.setProfile(QStringLiteral("bicycle"));
    });
    QVERIFY(transitProfileReplaced.beginThrough({route.coveredStart, route.transitStop, route.coveredEnd}));
    QCOMPARE(transitProfileOrder, (QStringList{QStringLiteral("car"), QStringLiteral("bicycle")}));
    QCOMPARE(transitProfileReplaced.profile(), QStringLiteral("bicycle"));
    QCOMPARE(transitProfileReplaced.state(), RoutePlanner::Calculating);
    QVERIFY(transitProfileReplaced.hasDestination());
    QTRY_COMPARE(transitProfileReplaced.state(), RoutePlanner::Ready);
    QCOMPARE(transitProfileReplaced.profile(), QStringLiteral("bicycle"));
    QVERIFY(QGeoCoordinate(transitProfileReplaced.points().first().y(), transitProfileReplaced.points().first().x())
                .distanceTo(QGeoCoordinate(route.coveredStart.y(), route.coveredStart.x())) < 1);
    QVERIFY(QGeoCoordinate(transitProfileReplaced.points().last().y(), transitProfileReplaced.points().last().x())
                .distanceTo(QGeoCoordinate(route.coveredEnd.y(), route.coveredEnd.x())) < 1);
}

void RoutePlannerPublicationTest::replaceFallbackSettingsDuringPublication()
{
    TransitFallback route;
    route.prepare();
    if (QTest::currentTestFailed())
        return;
    QTemporaryDir settingsDirectory;
    QVERIFY(settingsDirectory.isValid());
    QSettings firstSettings(settingsDirectory.filePath(QStringLiteral("first.ini")), QSettings::IniFormat);
    QSettings secondSettings(settingsDirectory.filePath(QStringLiteral("second.ini")), QSettings::IniFormat);
    RoutePlanner transitSettingsReplaced;
    transitSettingsReplaced.setMaps({route.transitMap});
    transitSettingsReplaced.setProfile(RouteProvider::transitProfile);
    transitSettingsReplaced.setSettings(firstSettings);
    int transitSettingsProfileChanges = 0;
    connect(&transitSettingsReplaced, &RoutePlanner::profileChanged, &transitSettingsReplaced, [&] {
        ++transitSettingsProfileChanges;
        if (transitSettingsProfileChanges == 1)
            transitSettingsReplaced.setSettings(secondSettings);
    });
    QVERIFY(transitSettingsReplaced.beginThrough({route.coveredStart, route.transitStop, route.coveredEnd}));
    QCOMPARE(transitSettingsProfileChanges, 1);
    QCOMPARE(transitSettingsReplaced.profile(), QStringLiteral("car"));
    QCOMPARE(transitSettingsReplaced.state(), RoutePlanner::Calculating);
    QVERIFY(transitSettingsReplaced.hasDestination());
    QTRY_COMPARE(transitSettingsReplaced.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(transitSettingsReplaced.points().first().y(), transitSettingsReplaced.points().first().x())
                .distanceTo(QGeoCoordinate(route.coveredStart.y(), route.coveredStart.x())) < 1);
    QVERIFY(QGeoCoordinate(transitSettingsReplaced.points().last().y(), transitSettingsReplaced.points().last().x())
                .distanceTo(QGeoCoordinate(route.coveredEnd.y(), route.coveredEnd.x())) < 1);
}

void RoutePlannerPublicationTest::repeatFallbackProfileDuringPublication()
{
    TransitFallback route;
    route.prepare();
    if (QTest::currentTestFailed())
        return;
    RoutePlanner idleSameProfile;
    idleSameProfile.setMaps({route.transitMap});
    idleSameProfile.setProfile(RouteProvider::transitProfile);
    connect(&idleSameProfile, &RoutePlanner::profileChanged, &idleSameProfile, [&] {
        idleSameProfile.setProfile(QStringLiteral("car"));
    });
    QVERIFY(idleSameProfile.beginThrough({route.coveredStart, route.transitStop, route.coveredEnd}));
    QCOMPARE(idleSameProfile.profile(), QStringLiteral("car"));
    QVERIFY(idleSameProfile.hasDestination());
    QTRY_COMPARE(idleSameProfile.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(idleSameProfile.points().first().y(), idleSameProfile.points().first().x())
                .distanceTo(QGeoCoordinate(route.coveredStart.y(), route.coveredStart.x())) < 1);
    QVERIFY(QGeoCoordinate(idleSameProfile.points().last().y(), idleSameProfile.points().last().x())
                .distanceTo(QGeoCoordinate(route.coveredEnd.y(), route.coveredEnd.x())) < 1);
}

void RoutePlannerPublicationTest::cancelFallbackDuringPublication()
{
    const QPointF start(0, 0), first(1, 0), destination(3, 0);
    RoutePlanner transitCancelled;
    transitCancelled.setProfile(RouteProvider::transitProfile);
    QStringList transitCancelOrder;
    connect(&transitCancelled, &RoutePlanner::profileChanged, &transitCancelled, [&] {
        transitCancelOrder.append(QStringLiteral("profile"));
        transitCancelled.clear();
    });
    QVERIFY(transitCancelled.beginThrough({start, first, destination}));
    QCOMPARE(transitCancelOrder, (QStringList{QStringLiteral("profile")}));
    QCOMPARE(transitCancelled.state(), RoutePlanner::Idle);
    QVERIFY(!transitCancelled.hasDestination());
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationDeletion()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    auto *throughDoomed = new RoutePlanner;
    throughDoomed->setProfile(RouteProvider::aircraftProfile);
    QPointer<RoutePlanner> throughGuard(throughDoomed);
    QStringList throughDeletionOrder;
    connect(throughDoomed, &RoutePlanner::navigationTargetSelected, throughDoomed,
            [&](const QPointF &, const QString &, bool) {
        throughDeletionOrder.append(QStringLiteral("selected"));
        delete throughDoomed;
    });
    QVERIFY(throughDoomed->beginThrough({start, first, destination}));
    QVERIFY(throughGuard.isNull());
    QCOMPARE(throughDeletionOrder, (QStringList{QStringLiteral("selected")}));

    auto *editDoomed = new RoutePlanner;
    editDoomed->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(editDoomed->beginThrough({start, first, destination}));
    QTRY_COMPARE(editDoomed->state(), RoutePlanner::Ready);
    editDoomed->beginStopEdit();
    QVERIFY(editDoomed->insertStop(second, 1));
    QPointer<RoutePlanner> editGuard(editDoomed);
    QStringList editDeletionOrder;
    connect(editDoomed, &RoutePlanner::navigationTargetSelected, editDoomed,
            [&](const QPointF &, const QString &, bool) {
        editDeletionOrder.append(QStringLiteral("selected"));
        delete editDoomed;
    });
    QVERIFY(editDoomed->applyStopEdit());
    QVERIFY(editGuard.isNull());
    QCOMPARE(editDeletionOrder, (QStringList{QStringLiteral("selected")}));

    auto *doomed = new RoutePlanner;
    doomed->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(doomed->quickActionPoint(start, 0));
    QPointer<RoutePlanner> guarded(doomed);
    QStringList deletionOrder;
    connect(doomed, &RoutePlanner::navigationTargetSelected, doomed,
            [&](const QPointF &, const QString &, bool) {
        deletionOrder.append(QStringLiteral("selected"));
        delete doomed;
    });
    doomed->choosePoint(destination);
    QVERIFY(guarded.isNull());
    QCOMPARE(deletionOrder, (QStringList{QStringLiteral("selected")}));
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationStopsActiveGuidance()
{
    const QPointF start(0, 0), destination(2, 1), replacement(4, 3);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    planner.beginTo(destination, fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    const auto route = planner.points();

    QSignalSpy selected(&planner, &RoutePlanner::navigationTargetSelected);
    QSignalSpy targets(&planner, &RoutePlanner::nextTargetChanged);
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    int nestedTargetCount = -1;
    connect(&planner, &RoutePlanner::navigationTargetSelected, &planner,
            [&](const QPointF &, const QString &, bool) {
        planner.stopGuidance();
        nestedTargetCount = targets.size();
    });

    QVERIFY(planner.quickActionPoint(replacement, 1));
    QCOMPARE(selected.size(), 1);
    QVERIFY(nestedTargetCount >= 1);
    QCOMPARE(targets.size(), nestedTargetCount);
    QCOMPARE(successes.size(), 0);
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QCOMPARE(planner.points(), route);
}

void RoutePlannerPublicationTest::routePlannerSelectionPublicationPreservesOrdinaryCalculation()
{
    const QPointF start(0, 0), destination(2, 1);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QStringList states;
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    bool stopped = false;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Calculating) {
            states.append(QStringLiteral("calculating"));
            if (!stopped) {
            stopped = true;
            planner.stopGuidance();
            }
        } else if (planner.state() == RoutePlanner::Ready) {
            states.append(QStringLiteral("ready"));
        }
    });

    planner.beginThrough({start, destination});
    QVERIFY(stopped);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(states, (QStringList{QStringLiteral("calculating"), QStringLiteral("ready")}));
    QCOMPARE(successes.size(), 1);
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QCOMPARE(planner.points().first(), start);
    QCOMPARE(planner.points().last(), destination);
}

void RoutePlannerPublicationTest::routePlannerQuickActionKeepsOrdinaryTargetSignal()
{
    const QPointF start(0, 0), destination(2, 1);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.quickActionPoint(start, 0));
    QStringList events;
    connect(&planner, &RoutePlanner::navigationTargetSelected, &planner,
            [&](const QPointF &, const QString &, bool) { events.append(QStringLiteral("selected")); });
    connect(&planner, &RoutePlanner::nextTargetChanged, &planner,
            [&] { events.append(QStringLiteral("target")); });
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Calculating)
            events.append(QStringLiteral("calculating"));
    });

    QVERIFY(planner.quickActionPoint(destination, 1));
    QCOMPARE(events, (QStringList{QStringLiteral("selected"),
                                  QStringLiteral("target"),
                                  QStringLiteral("calculating"),
                                  QStringLiteral("target"),
                                  QStringLiteral("target")}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
}

void RoutePlannerPublicationTest::routePlannerQuickActionArrivalPauseClearReentry()
{
    const QPointF start(0, 0), destination(2, 1);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    planner.beginTo(destination, fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    connect(&planner, &RoutePlanner::navigationChanged, &planner, [&] { planner.clear(); });

    QVERIFY(planner.quickActionRemoveNext());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.hasDestination());
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QVERIFY(!planner.arrivalPending());

    RoutePlanner paused;
    paused.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(paused.beginThrough({start, destination}));
    QTRY_COMPARE(paused.state(), RoutePlanner::Ready);
    paused.startGuidance();
    paused.updatePosition(fix);
    QVERIFY(paused.guiding());
    QSignalSpy pending(&paused, &RoutePlanner::arrivalPendingChanged);
    QVERIFY(paused.quickActionRemoveNext());
    QVERIFY(paused.guidancePaused());
    QVERIFY(paused.arrivalPending());
    QCOMPARE(pending.size(), 1);
}

void RoutePlannerPublicationTest::routePlannerQuickActionArrivalPauseDeletion()
{
    const QPointF start(0, 0), destination(2, 1);
    auto *planner = new RoutePlanner;
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    planner->beginTo(destination, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(fix);
    QVERIFY(planner->guiding());
    QPointer<RoutePlanner> alive(planner);
    connect(planner, &RoutePlanner::stopSpeaking, planner, [planner] { delete planner; });

    QVERIFY(planner->quickActionRemoveNext());
    QVERIFY(alive.isNull());
}

void RoutePlannerPublicationTest::routePlannerQuickActionStopRemovalClearReentry()
{
    const QPointF start(0, 0), stop(1, 0), destination(2, 1);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    planner.beginThrough({start, stop, destination});
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { planner.clear(); });

    QVERIFY(planner.quickActionRemoveNext());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.hasDestination());
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.arrivalPending());
}

void RoutePlannerPublicationTest::routePlannerQuickActionStopRemovalDeletion()
{
    const QPointF start(0, 0), stop(1, 0), destination(2, 1);
    auto *planner = new RoutePlanner;
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    planner->beginThrough({start, stop, destination});
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(fix);
    QVERIFY(planner->guiding());
    QPointer<RoutePlanner> alive(planner);
    connect(planner, &RoutePlanner::stopsChanged, planner, [planner] { delete planner; });

    QVERIFY(planner->quickActionRemoveNext());
    QVERIFY(alive.isNull());
}

void RoutePlannerPublicationTest::routePlannerQuickActionOrdinaryStopRemovalClearReentry()
{
    const QPointF start(0, 0), stop(1, 0), destination(2, 1);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginThrough({start, stop, destination});
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { planner.clear(); });

    QVERIFY(planner.quickActionRemoveNext());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.hasDestination());
    QVERIFY(!planner.arrivalPending());
}

void RoutePlannerPublicationTest::routePlannerQuickActionOrdinaryStopRemovalDeletion()
{
    const QPointF start(0, 0), stop(1, 0), destination(2, 1);
    auto *planner = new RoutePlanner;
    planner->setProfile(RouteProvider::aircraftProfile);
    planner->beginThrough({start, stop, destination});
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QPointer<RoutePlanner> alive(planner);
    connect(planner, &RoutePlanner::stopsChanged, planner, [planner] { delete planner; });

    QVERIFY(planner->quickActionRemoveNext());
    QVERIFY(alive.isNull());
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
}

void RoutePlannerPublicationTest::quickActionChangesEndpoints()
{
    const QPointF start(0, 0), early(1, 0), destination(2, 0);
    const QPointF last(4, 0), final(5, 0);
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
}

void RoutePlannerPublicationTest::quickActionDuringGuidance()
{
    const QPointF start(0, 0), early(1, 0), destination(2, 0);
    const QPointF last(4, 0), final(5, 0);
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
