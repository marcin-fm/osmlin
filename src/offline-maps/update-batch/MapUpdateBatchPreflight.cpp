#include "MapUpdateBatchPreflight.h"

#include <algorithm>

MapUpdateBatchPreflight::Snapshot MapUpdateBatchPreflight::select(
    const QList<MapCatalog::Entry> &catalog, const QSet<QString> &updates)
{
    Snapshot snapshot;
    for (const auto &entry : catalog) {
        if (updates.contains(entry.fileName))
            snapshot.queue.append(entry);
    }
    return snapshot;
}

long double MapUpdateBatchPreflight::peakSpace(const Snapshot &snapshot, const QList<qint64> &existingSizes)
{
    long double growth = 0;
    long double peak = 0;
    for (qsizetype index = 0; index < snapshot.queue.size(); ++index) {
        const auto &entry = snapshot.queue.at(index);
        const auto compressed = std::max<qint64>(0, entry.downloadSize);
        const auto expanded = std::max<qint64>(0, entry.installedSize);
        peak = std::max(peak, growth + static_cast<long double>(compressed) + expanded);
        if (entry.installedSize > 0) {
            const auto existing = std::max<qint64>(0, existingSizes.value(index, 0));
            growth = std::max<long double>(0, growth + static_cast<long double>(expanded) - existing);
        }
    }
    return peak;
}
