#pragma once

#include "../MapCatalog.h"

#include <QList>
#include <QSet>

namespace MapUpdateBatchPreflight {

struct Snapshot {
    QList<MapCatalog::Entry> queue;
};

Snapshot select(const QList<MapCatalog::Entry> &catalog, const QSet<QString> &updates);
long double peakSpace(const Snapshot &snapshot, const QList<qint64> &existingSizes);

}
