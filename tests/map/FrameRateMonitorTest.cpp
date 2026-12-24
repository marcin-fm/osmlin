#include "map/render-support/FrameRateMonitor.h"

#include <QSignalSpy>
#include <QtTest>

class FrameRateMonitorTest : public QObject
{
    Q_OBJECT

private slots:
    void staleRendererSnapshotCannotAffectNewSession();
    void synchronizedDisableAndRepeatedToggles();
    void snapshotSurvivesMonitorDestruction();
    void samplingRoundsAndSuppressesUnchangedValues();
    void disablePublishesResetSynchronously();
};

void FrameRateMonitorTest::staleRendererSnapshotCannotAffectNewSession()
{
    FrameRateMonitor monitor;
    QSignalSpy changes(&monitor, &FrameRateMonitor::rateChanged);
    monitor.setEnabled(true);
    const auto rendererA = monitor.snapshot();
    QVERIFY(rendererA);
    monitor.setEnabled(false);
    monitor.setEnabled(true);
    const auto rendererB = monitor.snapshot();
    QVERIFY(rendererB);
    QVERIFY(rendererA != rendererB);

    rendererA->fetch_add(9, std::memory_order_relaxed);
    monitor.sampleElapsed(1000);
    QCOMPARE(monitor.rate(), 0.0);
    QCOMPARE(changes.size(), 0);
    rendererB->fetch_add(3, std::memory_order_relaxed);
    monitor.sampleElapsed(1000);
    QCOMPARE(monitor.rate(), 3.0);
    QCOMPARE(changes.size(), 1);
}

void FrameRateMonitorTest::synchronizedDisableAndRepeatedToggles()
{
    FrameRateMonitor monitor;
    FrameRateMonitor::Counter renderer;
    for (int i = 0; i < 3; ++i) {
        monitor.setEnabled(true);
        const auto session = monitor.snapshot();
        QVERIFY(session);
        monitor.setEnabled(true);
        QCOMPARE(monitor.snapshot(), session);
        renderer = session;
        renderer->fetch_add(2, std::memory_order_relaxed);
        monitor.sampleElapsed(1000);
        QCOMPARE(monitor.rate(), 2.0);
        monitor.setEnabled(false);
        renderer = monitor.snapshot(); // renderer synchronization while disabled
        QVERIFY(!renderer);
        QCOMPARE(monitor.rate(), 0.0);
        monitor.setEnabled(false);
    }
}

void FrameRateMonitorTest::snapshotSurvivesMonitorDestruction()
{
    FrameRateMonitor::Counter renderer;
    {
        FrameRateMonitor monitor;
        monitor.setEnabled(true);
        renderer = monitor.snapshot();
    }
    QVERIFY(renderer);
    QCOMPARE(renderer->fetch_add(1, std::memory_order_relaxed), 0u);
    QCOMPARE(renderer->load(std::memory_order_relaxed), 1u);
}

void FrameRateMonitorTest::samplingRoundsAndSuppressesUnchangedValues()
{
    FrameRateMonitor monitor;
    QSignalSpy changes(&monitor, &FrameRateMonitor::rateChanged);
    monitor.setEnabled(true);
    const auto counter = monitor.snapshot();
    counter->fetch_add(2, std::memory_order_relaxed);
    monitor.sampleElapsed(3000);
    QCOMPARE(monitor.rate(), 0.7);
    QCOMPARE(changes.size(), 1);
    counter->fetch_add(2, std::memory_order_relaxed);
    monitor.sampleElapsed(3000);
    QCOMPARE(changes.size(), 1);
    counter->fetch_add(5, std::memory_order_relaxed);
    monitor.sampleElapsed(0);
    QCOMPARE(monitor.rate(), 0.0);
    QCOMPARE(changes.size(), 2);
}

void FrameRateMonitorTest::disablePublishesResetSynchronously()
{
    FrameRateMonitor monitor;
    monitor.setEnabled(true);
    monitor.snapshot()->fetch_add(2, std::memory_order_relaxed);
    monitor.sampleElapsed(1000);
    QStringList events;
    connect(&monitor, &FrameRateMonitor::rateChanged, &monitor, [&] {
        events.append(QStringLiteral("reset"));
        QVERIFY(!monitor.enabled());
        QVERIFY(!monitor.snapshot());
        QCOMPARE(monitor.rate(), 0.0);
    });
    monitor.setEnabled(false);
    events.append(QStringLiteral("returned"));
    QCOMPARE(events, QStringList({QStringLiteral("reset"), QStringLiteral("returned")}));
    monitor.setEnabled(false);
    QCOMPARE(events.size(), 2);
}

QTEST_GUILESS_MAIN(FrameRateMonitorTest)
#include "FrameRateMonitorTest.moc"
