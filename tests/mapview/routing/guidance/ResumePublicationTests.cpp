#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/RoutePlanner.h"

#include <QDateTime>
#include <QPointer>
#include <QSignalSpy>
#include <QtTest>

void MapViewTest::resumeYieldsToReentrantChanges_data()
{
    QTest::addColumn<bool>("atResumeSignal");
    QTest::addColumn<int>("reentry");
    QTest::newRow("changed-pause") << false << 0;
    QTest::newRow("changed-replace") << false << 1;
    QTest::newRow("changed-destroy") << false << 2;
    QTest::newRow("resumed-pause") << true << 0;
    QTest::newRow("resumed-replace") << true << 1;
    QTest::newRow("resumed-destroy") << true << 2;
}

void MapViewTest::resumeYieldsToReentrantChanges()
{
    QFETCH(bool, atResumeSignal);
    QFETCH(int, reentry);
    auto *planner = new RoutePlanner;
    planner->m_state = RoutePlanner::Ready;
    planner->m_result.m_route.points = {{0, 0}, {0, 0.02}};
    planner->m_result.m_route.distance = 2224;
    planner->m_planning.targets.m_destinationSet = true;
    planner->m_planning.targets.m_end = {0, 0.02};
    planner->startGuidance();
    planner->updatePosition(QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    planner->pauseGuidance();
    QVERIFY(planner->m_progressSession.latestFix().isValid());
    QVERIFY(planner->guidancePaused());
    QPointer<RoutePlanner> alive(planner);
    QSignalSpy resumed(planner, &RoutePlanner::guidanceResumed);
    bool interrupted = false;
    bool replaced = false;
    quint64 revisionAfterReentry = 0;
    const auto signal = atResumeSignal ? &RoutePlanner::guidanceResumed : &RoutePlanner::guidanceChanged;
    const auto connection = QObject::connect(planner, signal, planner, [&] {
        if (interrupted)
            return;
        interrupted = true;
        if (reentry == 2)
            delete alive.data();
        else if (reentry == 0)
            alive->pauseGuidance();
        else
            replaced = alive->quickActionPoint({0.01, 0.02}, 1);
        if (alive)
            revisionAfterReentry = alive->m_positionRevision;
    });

    planner->startGuidance();
    QObject::disconnect(connection);
    QVERIFY(interrupted);
    QCOMPARE(resumed.size(), atResumeSignal ? 1 : 0);
    if (reentry == 2) {
        QVERIFY(alive.isNull());
        return;
    }
    QVERIFY(alive);
    QCOMPARE(alive->m_positionRevision, revisionAfterReentry);
    if (reentry == 0)
        QVERIFY(alive->guidancePaused());
    else {
        QVERIFY(replaced);
        QCOMPARE(alive->m_planning.targets.end(), QPointF(0.01, 0.02));
    }
    delete alive.data();
}
