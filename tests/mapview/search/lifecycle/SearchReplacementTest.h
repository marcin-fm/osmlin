#pragma once

#include <QObject>

class SearchReplacementTest : public QObject
{
    Q_OBJECT

private slots:
    void coordinateResetKeepsReplacementBusyUntilCompletion();
    void busyObserverReplacesQueuedSearchWithCoordinates();
    void debouncesQueryQueuedDuringReset();
    void debouncesQueryQueuedFromCompletion();
};
