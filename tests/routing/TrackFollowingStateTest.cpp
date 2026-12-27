#include <OsmAndCore/QtExtensions.h>

#include "routing/provider/TrackFollowingState.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

class TrackFollowingStateTest final : public QObject
{
    Q_OBJECT
private slots:
    void derivesFollowRequestFromOwnedPolicy()
    {
        TrackFollowingState state;
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        RouteProvider::TrackSelection selection{document, 2, 3, true};
        selection.recalculateReverseRoute = false;
        state.loadPolicy(true, false, false);
        const QGeoPositionInfo initial({1, 2}, QDateTime::currentDateTimeUtc());
        state.replace(selection, initial);
        const auto request = state.calculationRequest({}, false, false);
        QCOMPARE(request.selection.segment, 2);
        QCOMPARE(request.selection.route, 3);
        QCOMPARE(request.selection.document.get(), document.get());
        QVERIFY(request.selection.reverse);
        QVERIFY(!request.selection.recalculateReverseRoute);
        QCOMPARE(request.approach.position, initial);
        QVERIFY(request.approach.fromBeginning);
        QVERIFY(!request.approach.routeConnections);

        const QGeoPositionInfo latest({3, 4}, QDateTime::currentDateTimeUtc());
        auto reroute = state.calculationRequest(latest, true, false);
        QCOMPARE(reroute.approach.position, latest);
        QVERIFY(reroute.approach.fromBeginning);
        QVERIFY(!reroute.approach.routeConnections);

        state.clear();
        QVERIFY(!state.active());
        QVERIFY(state.file().isEmpty());
        QVERIFY(!state.calculationRequest({}, false, false).selection.document);
    }

    void loadingReversePolicyDoesNotChangeActiveSelection()
    {
        TrackFollowingState state;
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        RouteProvider::TrackSelection selection{document};
        selection.recalculateReverseRoute = true;
        state.replace(selection, {});

        state.loadPolicy(false, false, false);
        QVERIFY(!state.recalculateReverse());
        QVERIFY(state.selection().recalculateReverseRoute);

        state.setRecalculateReverse(false, nullptr);
        QVERIFY(!state.selection().recalculateReverseRoute);
    }
};

QTEST_GUILESS_MAIN(TrackFollowingStateTest)
#include "TrackFollowingStateTest.moc"
