#pragma once

#include <QObject>

class ResourceRestoreTest : public QObject
{
    Q_OBJECT
private slots:
    void rejectsNestedStyleConflictAfterJournalRemoval();
    void keepsTrackWhenMapDirectoryIsBlocked();
};
