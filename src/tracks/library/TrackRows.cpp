#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"

QString Tracks::entryIdentity(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).identity.toString() : QString();
}

int Tracks::rowForIdentity(const QString &identity) const
{
    const QUuid token(identity);
    if (token.isNull())
        return -1;
    for (int row = 0; row < rowCount(); ++row) {
        if (m_tracks.at(row).identity == token)
            return row;
    }
    return -1;
}

QString Tracks::renameTrackForIdentity(const QString &identity, const QString &name)
{
    const int row = rowForIdentity(identity);
    if (row < 0) {
        setError(tr("The saved GPX track is no longer available."));
        return {};
    }
    return renameTrack(row, name);
}

void Tracks::restoreErrorIfUnchanged(const QString &expected, const QString &previous)
{
    if (m_error == expected)
        setError(previous);
}

bool Tracks::removeTrackForIdentity(const QString &identity)
{
    const int row = rowForIdentity(identity);
    if (row < 0) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }
    return removeTrack(row);
}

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
    // Invalidate before rowsAboutToBeRemoved observers can issue actions.
    m_tracks[row].identity = QUuid();
    beginRemoveRows({}, row, row);
    m_tracks.removeAt(row);
    m_rowsByFile.reset();
    endRemoveRows();
    emit countChanged();
}
