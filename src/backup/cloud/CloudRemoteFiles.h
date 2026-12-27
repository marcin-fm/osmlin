#pragma once

#include <QVariantMap>

class CloudInventory;

// Decides which inventory-backed remote versions can be acted on.
class CloudRemoteFiles
{
public:
    explicit CloudRemoteFiles(const CloudInventory &inventory) : m_inventory(inventory) {}

    bool canRestore(const QVariantMap &version, bool signedIn, bool hasBackup,
                    bool searchHistory, bool navigationHistory) const;
    QVariantMap deleteVersion(const QVariantMap &version, bool signedIn) const;
    QVariantMap restoreFromTrash(const QVariantMap &version, bool signedIn) const;
    QVariantMap moveToTrash(const QVariantMap &version, bool signedIn) const;
    QString trashInfoName(const QVariantMap &row) const;
    static QString deletionAge(qint64 deletedAt, qint64 now);

private:
    const CloudInventory &m_inventory;
};
