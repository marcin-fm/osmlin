#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QtGlobal>
#include <algorithm>
#include <cstdlib>

// Event times are sorted as Android's track database rows are. A legacy
// boundary has no recoverable marker time and is retained conservatively.
struct RecordingSplitEvent {
    qint64 time;
    int fixIndex;
    bool marker;
    bool legacyBoundary;
};

struct RecordingSplitGroup {
    QDate date;
    QList<QList<int>> segments;
};

inline QList<RecordingSplitGroup> splitRecordedEvents(QList<RecordingSplitEvent> events, bool autoSplit)
{
    std::stable_sort(events.begin(), events.end(), [](const auto &a, const auto &b) {
        return a.time < b.time;
    });
    QList<RecordingSplitGroup> groups;
    qint64 previousTime = 0;
    qint64 previousInterval = 0;
    for (const auto &event : events) {
        const qint64 interval = qAbs(event.time - previousTime);
        const bool sameSegment = !groups.isEmpty() && !event.marker && !event.legacyBoundary
            && (!autoSplit || interval < 360000
                || (previousInterval > 0 && interval / 10 < previousInterval));
        if (sameSegment) {
            groups.last().segments.last().append(event.fixIndex);
        } else if (!groups.isEmpty() && (autoSplit || event.marker || event.legacyBoundary)
                   && interval < 7200000) {
            groups.last().segments.append(QList<int>{});
            if (!event.marker)
                groups.last().segments.last().append(event.fixIndex);
        } else {
            groups.append(RecordingSplitGroup{QDateTime::fromMSecsSinceEpoch(event.time).date(),
                                              {QList<int>{}}});
            if (!event.marker)
                groups.last().segments.last().append(event.fixIndex);
        }
        previousInterval = interval;
        previousTime = event.time;
    }
    return groups;
}
