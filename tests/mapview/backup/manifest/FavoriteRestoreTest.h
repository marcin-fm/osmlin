#pragma once

#include <QObject>

class FavoriteRestoreTest : public QObject
{
    Q_OBJECT
private slots:
    void resolvesGroupConflictsAfterReopen();
    void rollsBackTrackWhenHistoryCannotBeSaved();
};
