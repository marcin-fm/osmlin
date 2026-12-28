#include <OsmAndCore/QtExtensions.h>

#include "TrackGpsFilterTransaction.h"
#include "tracks/filter/TrackFilter.h"
#include "tracks/Tracks.h"
#include "tracks/rendering/TrackDisplayCoordinator.h"

#include <QPointer>
#include <utility>

bool TrackGpsFilterTransaction::set(const QString &fileName, const QVariantMap &options)
{
    const int row = m_tracks.rowForFile(fileName);
    if (row < 0 || m_tracks.managedFilePath(fileName).isEmpty()) {
        m_tracks.setError(Tracks::tr("The saved GPX track is no longer available."));
        return false;
    }
    if (!options.isEmpty() && !TrackFilter::parseOptions(options)) {
        m_tracks.setError(Tracks::tr("Check the GPS filter limits."));
        return false;
    }
    auto &track = m_tracks.m_tracks[row];
    const auto previous = std::exchange(track.gpsFilter, options);
    QString error;
    m_tracks.saveSettings(-1, &error);
    if (!error.isEmpty()) {
        track.gpsFilter = previous;
        m_tracks.setError(error);
        return false;
    }

    const auto commit = ++m_commit;
    const QPointer<Tracks> alive(&m_tracks);
    m_tracks.setError({});
    if (!alive || commit != m_commit)
        return true;
    m_tracks.refreshFilteredDisplay();
    if (!alive || commit != m_commit)
        return true;
    m_tracks.m_display->publishVisibility();
    return true;
}
