#pragma once

#include <QObject>

class SearchHistoryDeletionTest : public QObject
{
    Q_OBJECT

private slots:
    void deletesIdentityAcrossStoreObservers();
    void rejectsInvalidDeletionIdentities();
    void rejectsIdentityRemovedByObserver();
    void attemptsSecondStoreAfterSaveFailure();
};
