#include "tracks/recording/RecordingSplit.h"

#include <QTimeZone>
#include <QtTest>

class RecordingSplitTest : public QObject
{
    Q_OBJECT

private slots:
    void splitsAutomaticExportsAtStrictTimeAndIntervalThresholds();
    void preservesExplicitAndLegacyRecordingExportMarkers();
    void keepsRecordingExportDateAcrossMidnight();
};

void RecordingSplitTest::splitsAutomaticExportsAtStrictTimeAndIntervalThresholds()
{
    // Export reconstruction differs from the live three-minute gap.
    const qint64 base = QDateTime(QDate(2026, 12, 5), QTime(12, 0), QTimeZone::UTC).toMSecsSinceEpoch();
    // Both Android thresholds are strict; establish a short previous interval.
    const QList<RecordingSplitEvent> gaps = {
        {base, 0, false, false}, {base + 1000, 1, false, false},
        {base + 361000, 2, false, false}, {base + 7561000, 3, false, false}
    };
    const auto split = splitRecordedEvents(gaps, true);
    QCOMPARE(split.size(), 2);
    QCOMPARE(split.at(0).segments.size(), 2);
    QCOMPARE(split.at(0).segments.at(0), (QList<int>{0, 1}));
    QCOMPARE(split.at(0).segments.at(1), (QList<int>{2}));
    QCOMPARE(split.at(1).segments.first(), (QList<int>{3}));
    // At six minutes the alternative tenfold interval test is also strict.
    // One millisecond below ten times the preceding interval stays together.
    for (const qint64 delta : {qint64(399999), qint64(400000), qint64(400001)}) {
        const auto boundary = splitRecordedEvents({
            {base, 0, false, false}, {base + 40000, 1, false, false},
            {base + 40000 + delta, 2, false, false}}, true);
        QCOMPARE(boundary.size(), 1);
        QCOMPARE(boundary.first().segments.size(), delta < 400000 ? 1 : 2);
    }
    for (const qint64 delta : {qint64(359999), qint64(360000), qint64(360001),
                                qint64(7199999), qint64(7200000), qint64(7200001)}) {
        const QList<RecordingSplitEvent> events = {
            {base, 0, false, false}, {base + 1000, 1, false, false},
            {base + 1000 + delta, 2, false, false}};
        const auto automatic = splitRecordedEvents(events, true);
        QCOMPARE(automatic.size(), delta < 7200000 ? 1 : 2);
        if (delta < 7200000)
            QCOMPARE(automatic.first().segments.size(), delta < 360000 ? 1 : 2);
        const auto disabled = splitRecordedEvents(events, false);
        QCOMPARE(disabled.size(), 1);
        QCOMPARE(disabled.first().segments.first(), (QList<int>{0, 1, 2}));
    }
    // The tenfold rule precedes even the two-hour track boundary.
    const auto longPrevious = splitRecordedEvents({
        {base, 0, false, false}, {base + 1000000, 1, false, false},
        {base + 8200000, 2, false, false}}, true);
    QCOMPARE(longPrevious.size(), 1);
    QCOMPARE(longPrevious.last().segments.last(), (QList<int>{0, 1, 2}));
}

void RecordingSplitTest::preservesExplicitAndLegacyRecordingExportMarkers()
{
    const qint64 base = QDateTime(QDate(2026, 12, 5), QTime(12, 0), QTimeZone::UTC).toMSecsSinceEpoch();
    const QList<RecordingSplitEvent> gaps = {
        {base, 0, false, false}, {base + 1000, 1, false, false},
        {base + 361000, 2, false, false}, {base + 7561000, 3, false, false}
    };
    // Explicit breaks split even with auto-splitting disabled, and an exact
    // two-hour marker starts a new track without becoming a recorded fix.
    for (const qint64 delta : {qint64(7199999), qint64(7200000)}) {
        const auto boundary = splitRecordedEvents({
            {base, 0, false, false}, {base + delta, -1, true, false},
            {base + delta + 1000, 1, false, false}}, false);
        QCOMPARE(boundary.size(), delta < 7200000 ? 1 : 2);
        QCOMPARE(boundary.last().segments.last(), (QList<int>{1}));
    }
    const auto unsplit = splitRecordedEvents(gaps, false);
    QCOMPARE(unsplit.size(), 1);
    QCOMPARE(unsplit.first().segments.first(), (QList<int>{0, 1, 2, 3}));
    const QList<RecordingSplitEvent> markers = {
        {base, 0, false, false}, {base + 1000, -1, true, false},
        {base + 2000, 1, false, false}, {base + 3000, 2, false, true}
    };
    const auto explicitAndLegacy = splitRecordedEvents(markers, false);
    QCOMPARE(explicitAndLegacy.size(), 1);
    QCOMPARE(explicitAndLegacy.first().segments.size(), 3);
    QCOMPARE(explicitAndLegacy.first().segments.at(1), (QList<int>{1}));
    QCOMPARE(explicitAndLegacy.first().segments.at(2), (QList<int>{2}));
    // A legacy boundary survives the transition to new-format rows.
    const auto migration = splitRecordedEvents({
        {base, 0, false, false}, {base + 1000, 1, false, true},
        {base + 2000, 2, false, false}}, false);
    QCOMPARE(migration.size(), 1);
    QCOMPARE(migration.first().segments.size(), 2);
    QCOMPARE(migration.first().segments.last(), (QList<int>{1, 2}));
    // Events are sorted by stored timestamp; equal times retain insertion order.
    const auto ordering = splitRecordedEvents({
        {base + 2000, 2, false, false}, {base, 0, false, false},
        {base + 1000, 1, false, false}, {base + 1000, -1, true, false}}, false);
    QCOMPARE(ordering.size(), 1);
    QCOMPARE(ordering.first().segments.size(), 2);
    QCOMPARE(ordering.first().segments.first(), (QList<int>{0, 1}));
    QCOMPARE(ordering.first().segments.last(), (QList<int>{2}));
}

void RecordingSplitTest::keepsRecordingExportDateAcrossMidnight()
{
    // Crossing midnight alone does not start a new Android GPX file: the
    // date belongs to the event that created the track.
    const auto midnight = QDateTime(QDate(2026, 12, 4), QTime(23, 59, 59),
                                    QTimeZone::systemTimeZone()).toMSecsSinceEpoch();
    const auto overnight = splitRecordedEvents({
        {midnight, 0, false, false}, {midnight + 2000, 1, false, false}}, true);
    QCOMPARE(overnight.size(), 1);
    QCOMPARE(overnight.first().date, QDate(2026, 12, 4));
    QCOMPARE(overnight.first().segments.first(), (QList<int>{0, 1}));
}

QTEST_APPLESS_MAIN(RecordingSplitTest)
#include "RecordingSplitTest.moc"
