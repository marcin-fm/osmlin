#include "LiveMapInventory.h"

#include "offline-maps/MapCatalog.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <limits>
#include <utility>

namespace {

const auto liveFolder = QStringLiteral("live");
const auto monthlySuffix = QStringLiteral("_00.live.obf");

QStringList localFiles(const QDir &directory)
{
    return directory.entryList({QStringLiteral("*.obf")}, QDir::Files | QDir::Readable, QDir::Name);
}

}

LiveMapInventory::Change LiveMapInventory::refresh(const QDir &mapsDirectory)
{
    QHash<QUrl, qint64> current;
    const QFileInfo liveDir(mapsDirectory.filePath(liveFolder));
    if (!liveDir.isSymLink() && liveDir.isDir()) {
        QHash<QString, qint64> baseDates;
        const QDir live(liveDir.absoluteFilePath());
        const auto patches = localFiles(live);
        QSet<QString> regions;
        for (const auto &patch : patches)
            regions.insert(MapCatalog::livePatchRegion(patch).toCaseFolded());
        for (const auto &name : localFiles(mapsDirectory)) {
            const auto region = MapCatalog::liveRegion(name).toCaseFolded();
            if (region.isEmpty() || !regions.contains(region))
                continue;
            const auto timestamp = MapCatalog::installedTimestamp(mapsDirectory.filePath(name));
            const auto previous = baseDates.value(region, std::numeric_limits<qint64>::max());
            if (timestamp > 0)
                baseDates.insert(region, std::min(previous, timestamp));
        }

        QHash<QString, qint64> monthDates;
        for (const auto &patch : patches) {
            const auto region = MapCatalog::livePatchRegion(patch).toCaseFolded();
            const auto base = baseDates.value(region);
            const auto path = live.absoluteFilePath(patch);
            if (base <= 0 || QFileInfo(path).isSymLink())
                continue;
            const auto timestamp = MapCatalog::liveTimestamp(path);
            if (timestamp <= base)
                continue;
            if (patch.endsWith(monthlySuffix, Qt::CaseInsensitive))
                monthDates.insert(patch.chopped(monthlySuffix.size()).toCaseFolded(), timestamp);
            current.insert(QUrl::fromLocalFile(path), timestamp);
        }
        for (auto it = current.begin(); it != current.end();) {
            const auto name = QFileInfo(it.key().toLocalFile()).fileName();
            if (!name.endsWith(monthlySuffix, Qt::CaseInsensitive)
                && monthDates.value(name.chopped(monthlySuffix.size()).toCaseFolded()) >= it.value())
                it = current.erase(it);
            else
                ++it;
        }
    }

    Change change;
    for (auto it = m_files.cbegin(); it != m_files.cend(); ++it)
        if (!current.contains(it.key()))
            change.removed.append(it.key());
    for (auto it = current.cbegin(); it != current.cend(); ++it)
        if (m_files.value(it.key()) != it.value())
            change.installed.append(it.key());
    m_files = std::move(current);
    return change;
}

QList<QUrl> LiveMapInventory::files() const
{
    auto result = m_files.keys();
    std::sort(result.begin(), result.end());
    return result;
}

qint64 LiveMapInventory::timestampFor(const QString &baseMap, const QString &region,
                                      const QDir &mapsDirectory) const
{
    auto timestamp = MapCatalog::installedTimestamp(mapsDirectory.filePath(baseMap));
    if (timestamp <= 0)
        return timestamp;
    for (auto it = m_files.cbegin(); it != m_files.cend(); ++it) {
        const auto patch = MapCatalog::livePatchRegion(QFileInfo(it.key().toLocalFile()).fileName());
        if (patch.compare(region, Qt::CaseInsensitive) == 0)
            timestamp = std::max(timestamp, it.value());
    }
    return timestamp;
}
