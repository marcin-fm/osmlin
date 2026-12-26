#pragma once

#include <QObject>

class FavoriteAppearanceTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsInvalidFavoriteAppearance_data();
    void rejectsInvalidFavoriteAppearance();
    void favoriteGroupTransactionsPublishOnlyAfterSave();
    void renameCallerIdentityDuringReset();
    void favoriteGroupJournalReplaysFromRevision();
};
