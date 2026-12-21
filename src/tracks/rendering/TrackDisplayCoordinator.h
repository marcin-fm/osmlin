#pragma once

#include "FilteredTrackDisplay.h"
#include "TrackSlopeDisplay.h"

#include <functional>
#include <memory>

class TrackDisplayCoordinator
{
public:
    struct Track {
        QString file;
        QList<Tracks::Segment> segments;
        QVariantMap filter;
        QVariantMap appearance;
        bool joined;
    };
    using Snapshot = QList<Track>;

    TrackDisplayCoordinator(QString directory, std::function<Snapshot()> snapshot,
                            std::function<void()> publish);
    ~TrackDisplayCoordinator();

    void refresh();
    void refreshSlope();
    void stopSlope();
    void publishVisibility();
    bool publishing() const { return m_publishing; }
    QList<Tracks::Segment> visibleSegments() const;

    FilteredTrackDisplay &filterForTesting() { return *m_filter; }
    TrackSlopeDisplay &slopeForTesting() { return *m_slope; }

private:
    TrackSlopeDisplay::Requests slopeInputs() const;
    const QList<Tracks::Segment> &displaySegments(const Track &track) const;

    QString m_directory;
    std::function<Snapshot()> m_snapshot;
    std::function<void()> m_publish;
    std::unique_ptr<FilteredTrackDisplay> m_filter;
    std::unique_ptr<TrackSlopeDisplay> m_slope;
    bool m_publishing = false;
};
