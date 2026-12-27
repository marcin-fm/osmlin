#pragma once

#include "LocalMapOrder.h"
#include "offline-maps/MapRegionBrowser.h"

#include <QFileInfo>
#include <QSettings>
#include <algorithm>

// Owns the local-list sort preference and the filesystem data used to sort it.
class LocalMapSorting
{
public:
    using Sort = LocalMapOrder::Sort;

    Sort sort() const { return m_sort; }

    bool setSort(Sort sort)
    {
        if ((sort != Sort::Name && sort != Sort::LargestFirst && sort != Sort::NameDescending)
            || m_sort == sort)
            return false;
        m_sort = sort;
        if (m_settings)
            m_settings->setValue(QStringLiteral("downloads/localSort"), int(sort));
        return true;
    }

    bool setSettings(QSettings &settings)
    {
        m_settings = &settings;
        bool valid = false;
        const auto saved = settings.value(QStringLiteral("downloads/localSort"), int(Sort::Name)).toInt(&valid);
        const auto sort = valid && (saved == int(Sort::LargestFirst) || saved == int(Sort::NameDescending))
            ? static_cast<Sort>(saved) : Sort::Name;
        const bool changed = m_sort != sort;
        m_sort = sort;
        return changed;
    }

    void order(QList<MapRegionBrowser::Row> &rows, const QDir &directory,
               const MapRegionBrowser::LocalPath &localPath) const
    {
        for (auto &row : rows) {
            const auto path = row.backedUp
                ? directory.filePath(QStringLiteral("backup/") + row.entry.fileName)
                : localPath(row.entry);
            const QFileInfo file(path);
            row.localSize = file.isFile() ? file.size() : -1;
        }
        std::stable_sort(rows.begin(), rows.end(), [this](const auto &a, const auto &b) {
            return LocalMapOrder::precedes(
                a.backedUp, a.entry.type, a.localSize, a.entry.title,
                b.backedUp, b.entry.type, b.localSize, b.entry.title, m_sort);
        });
    }

private:
    QSettings *m_settings = nullptr;
    Sort m_sort = Sort::Name;
};
