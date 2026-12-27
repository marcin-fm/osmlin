#include <OsmAndCore/QtExtensions.h>

#include "CloudGpxImport.h"

#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "tracks/appearance/TrackAppearancePolicy.h"

#include <OsmAndCore/GpxDocument.h>

#include <QCoreApplication>
#include <QUrl>

#include <utility>

CloudGpxImport::CloudGpxImport(QObject *owner, Favorites &favorites, Tracks &tracks)
    : m_owner(owner), m_favorites(favorites), m_tracks(tracks)
{
}

CloudGpxImport::Result CloudGpxImport::import(const QString &path, bool favorites, const QString &folder,
                                              const CloudGpx::Appearance &appearance, bool &appearanceSaved,
                                              qint64 sourceTime, bool &timeSaved)
{
    const auto owner = m_owner;
    if (favorites) {
        const auto document = OsmAnd::GpxDocument::loadFrom(path);
        if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
            return {true, false, QCoreApplication::translate("PlaceBackup", "The cloud file contains no valid favorites.")};
        const bool imported = m_favorites.importBackup({document});
        if (!owner)
            return {false, false, {}};
        if (!imported)
            return {true, false, m_favorites.error()};
    } else {
        if (!Tracks::canImportGpx(path))
            return {true, false, QCoreApplication::translate("PlaceBackup", "The cloud file contains no valid track geometry or waypoints.")};
        QStringList created;
        QString importedFile;
        const bool folderReady = m_tracks.ensureFolder(folder, created);
        if (!owner)
            return {false, false, {}};
        const bool imported = folderReady
            && m_tracks.importGpxWithSourceTime(QUrl::fromLocalFile(path), folder, sourceTime, timeSaved, &importedFile);
        if (!owner)
            return {false, false, {}};
        if (!imported) {
            const auto error = m_tracks.error();
            for (auto it = created.crbegin(); it != created.crend(); ++it) {
                m_tracks.removeEmptyFolder(*it);
                if (!owner)
                    return {false, false, {}};
            }
            return {true, false, error};
        }
        const bool wasImporting = std::exchange(m_importingTrackSettings, true);
        const auto row = m_tracks.rowForFile(importedFile);
        const auto restoredAppearance = TrackAppearancePolicy::restoredAppearance(appearance.color, appearance.width);
        appearanceSaved = !restoredAppearance.hasValue
            || m_tracks.setAppearance(row, restoredAppearance.color, restoredAppearance.width);
        if (!owner)
            return {false, false, {}};
        if (appearance.split) {
            const auto &split = *appearance.split;
            const bool splitSaved = m_tracks.setSplitOptions(row, split.type, split.interval);
            if (!owner)
                return {false, false, {}};
            appearanceSaved = appearanceSaved && splitSaved;
        }
        m_importingTrackSettings = wasImporting;
    }
    return {true, true, {}};
}
