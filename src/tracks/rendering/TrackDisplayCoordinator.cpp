#include <OsmAndCore/QtExtensions.h>

#include "TrackDisplayCoordinator.h"
#include "TrackRenderAppearance.h"
#include "tracks/appearance/TrackPaletteFiles.h"

#include <QDir>
#include <utility>

TrackDisplayCoordinator::TrackDisplayCoordinator(QString directory, std::function<Snapshot()> snapshot,
                                                 std::function<void()> publish)
    : m_directory(std::move(directory)), m_snapshot(std::move(snapshot)), m_publish(std::move(publish)),
      m_filter(std::make_unique<FilteredTrackDisplay>()), m_slope(std::make_unique<TrackSlopeDisplay>())
{
    m_slope->inputs = [this] { return slopeInputs(); };
    m_slope->publish = [this] { publishVisibility(); };
    m_filter->publish = [this] {
        refreshSlope();
        publishVisibility();
    };
}

TrackDisplayCoordinator::~TrackDisplayCoordinator()
{
    stopSlope();
    m_filter.reset();
}

void TrackDisplayCoordinator::stopSlope()
{
    m_slope.reset();
}

void TrackDisplayCoordinator::publishVisibility()
{
    // Both the callback and its nesting state must outlive a synchronous
    // observer that destroys the coordinator.
    const auto depth = m_publicationDepth;
    const auto publish = m_publish;
    struct PublicationGuard {
        std::shared_ptr<unsigned> depth;
        explicit PublicationGuard(std::shared_ptr<unsigned> value) : depth(std::move(value)) { ++*depth; }
        ~PublicationGuard() { --*depth; }
    } guard(depth);
    publish();
}

void TrackDisplayCoordinator::refresh()
{
    QList<FilteredTrackDisplay::Request> requests;
    for (const auto &track : m_snapshot())
        if (!track.filter.isEmpty())
            requests.append({track.file, track.filter, track.joined});
    const bool hadFilteredSegments = m_filter->refresh(m_directory, requests);
    refreshSlope();
    if (hadFilteredSegments) {
        const std::weak_ptr<const bool> alive = m_lifetime;
        publishVisibility();
        if (alive.expired())
            return;
    }
    m_filter->start();
}

void TrackDisplayCoordinator::refreshSlope()
{
    m_slope->refresh();
}

const QList<Tracks::Segment> &TrackDisplayCoordinator::displaySegments(const Track &track) const
{
    const auto it = m_filter->results().constFind(track.file);
    return track.filter.isEmpty() || it == m_filter->results().cend() ? track.segments : it.value();
}

TrackSlopeDisplay::Requests TrackDisplayCoordinator::slopeInputs() const
{
    TrackSlopeDisplay::Requests requests;
    for (const auto &track : m_snapshot()) {
        if (track.appearance.value(QStringLiteral("coloring")).toString() != u"slope")
            continue;
        auto &inputs = requests[track.file];
        for (const auto &segment : displaySegments(track))
            inputs.append({segment.points, segment.elevations});
    }
    return requests;
}

QList<Tracks::Segment> TrackDisplayCoordinator::visibleSegments() const
{
    QList<Tracks::Segment> segments;
    for (const auto &track : m_snapshot()) {
        const auto coloring = track.appearance.value(QStringLiteral("coloring")).toString();
        const auto paletteName = track.appearance.value(QStringLiteral("gradientPalette")).toString();
        const auto palette = TrackPaletteFiles::load(
            QDir(m_directory).filePath(QStringLiteral("../color-palette")), coloring, paletteName);
        const auto &slopes = m_slope->results();
        const auto it = slopes.constFind(track.file);
        segments.append(TrackRenderAppearance::apply(displaySegments(track), track.appearance, palette,
                                                     it == slopes.cend() ? nullptr : &it.value()));
    }
    return segments;
}
