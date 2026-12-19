#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"

int Tracks::rowForFile(const QString &fileName) const
{
    if (!m_rowsByFile) {
        auto &rows = m_rowsByFile.emplace();
        rows.reserve(rowCount());
        // A replacement temporarily has two rows with the same path. Preserve
        // the first match even for observers called before removal completes.
        for (int row = rowCount() - 1; row >= 0; --row)
            rows.insert(m_tracks.at(row).file, row);
    }
    return m_rowsByFile->value(fileName, -1);
}

void Tracks::addTrack(Track track)
{
    const int row = rowCount();
    beginInsertRows({}, row, row);
    if (m_rowsByFile && !m_rowsByFile->contains(track.file))
        m_rowsByFile->insert(track.file, row);
    m_tracks.append(std::move(track));
    endInsertRows();
    emit countChanged();
    setError({});
    emit visibilityChanged();
}

void Tracks::removeLibraryRow(int row)
{
    beginRemoveRows({}, row, row);
    m_tracks.removeAt(row);
    m_rowsByFile.reset();
    endRemoveRows();
    emit countChanged();
}
