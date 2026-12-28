#pragma once

#include "offline-maps/MapCatalog.h"

#include <QDir>
#include <QSet>
#include <functional>

class InstalledMapInventory
{
public:
    using LocalPath = std::function<QString(const MapCatalog::Entry &)>;

    struct Change {
        int previousUpdateCount = 0;
        int activeNetworkUpdateCount = 0;
    };

    Change refresh(const QList<MapCatalog::Entry> &entries, const QDir &directory,
                   bool catalogFromNetwork, const LocalPath &localPath);

    const QSet<QString> &updates() const { return m_updates; }

private:
    QSet<QString> m_updates;
};
