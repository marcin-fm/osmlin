#pragma once

#include <QString>
#include <QVariantMap>

class Tracks;

// Owns the settings commit and its authority to publish the resulting display.
class TrackGpsFilterTransaction
{
public:
    explicit TrackGpsFilterTransaction(Tracks &tracks) : m_tracks(tracks) {}

    bool set(const QString &fileName, const QVariantMap &options);

private:
    Tracks &m_tracks;
    quint64 m_commit = 0;
};
