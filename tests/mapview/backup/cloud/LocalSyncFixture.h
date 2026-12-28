#pragma once

#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QSettings>
#include <QTemporaryDir>

namespace CloudBackupTestSupport {
// The caller validates the directory and owns the server and cloud client.
// The local backup must be destroyed before either store.
struct LocalSyncFixture {
    explicit LocalSyncFixture(const QTemporaryDir &directory)
        : settings(directory.filePath("sync.ini"), QSettings::IniFormat),
          favorites(directory.filePath("favorites.gpx")),
          tracks(directory.filePath("tracks")), local(favorites, tracks)
    {}

    QSettings settings;
    Favorites favorites;
    Tracks tracks;
    PlaceBackup local;
};
}
