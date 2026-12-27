#pragma once

#include "backup/CloudGpx.h"

#include <QPointer>
#include <QString>

class Favorites;
class QObject;
class Tracks;

// Imports a downloaded GPX as a new local copy, not a conflict replacement.
class CloudGpxImport
{
public:
    struct Result {
        bool ownerAlive;
        bool imported;
        QString error;
    };

    CloudGpxImport(QObject *owner, Favorites &favorites, Tracks &tracks);
    Result import(const QString &path, bool favorites, const QString &folder,
                  const CloudGpx::Appearance &appearance, bool &appearanceSaved,
                  qint64 sourceTime, bool &timeSaved);
    bool importingTrackSettings() const { return m_importingTrackSettings; }

private:
    QPointer<QObject> m_owner;
    Favorites &m_favorites;
    Tracks &m_tracks;
    bool m_importingTrackSettings = false;
};
