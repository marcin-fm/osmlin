#include <OsmAndCore/QtExtensions.h>

#include "FilteredTrackDisplay.h"
#include "tracks/filter/TrackFilter.h"
#include "TrackRenderGeometry.h"
#include "tracks/analysis/TrackAnalysis.h"
#include "tracks/appearance/TrackPathName.h"
#include "tracks/route-info/RouteInfoSegments.h"
#include <OsmAndCore/GpxDocument.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using Gpx = OsmAnd::GpxDocument;
using TrackPathName::validPathName;
using TrackRenderGeometry::appendSegments;
using TrackRenderGeometry::gpxColor;
using FilterResult = QPair<QHash<QString, QList<Tracks::Segment>>, QHash<QString, QByteArray>>;

// Resolve each component relative to an open directory, never following symlinks.
static int openManagedFilterSource(const QString &directory, const QString &name)
{
    if (directory.isEmpty())
        return -1;
    const auto parts = name.split(u'/');
    if (parts.isEmpty() || std::any_of(parts.cbegin(), parts.cend(),
                                       [](const QString &part) { return !validPathName(part); }))
        return -1;
    const auto absolute = QDir(directory).absolutePath();
    int parent = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
        return -1;
    for (const auto &part : absolute.split(u'/', Qt::SkipEmptyParts)) {
        const int next = ::openat(parent, QFile::encodeName(part).constData(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        ::close(parent);
        if (next < 0)
            return -1;
        parent = next;
    }
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const bool last = i == parts.size() - 1;
        const int fd = ::openat(parent, QFile::encodeName(parts.at(i)).constData(),
                                O_RDONLY | O_CLOEXEC | O_NOFOLLOW | (last ? O_NONBLOCK : O_DIRECTORY));
        ::close(parent);
        if (fd < 0)
            return -1;
        parent = fd;
    }
    struct stat status {};
    if (::fstat(parent, &status) != 0 || !S_ISREG(status.st_mode)) {
        ::close(parent);
        return -1;
    }
    return parent;
}

static QByteArray filterSourceIdentity(int fd)
{
    struct stat s {};
    if (fd < 0 || ::fstat(fd, &s) != 0 || !S_ISREG(s.st_mode))
        return {};
    return QByteArray::number(s.st_dev) + ':' + QByteArray::number(s.st_ino) + ':'
        + QByteArray::number(s.st_size) + ':' + QByteArray::number(s.st_mtim.tv_sec) + ':'
        + QByteArray::number(s.st_mtim.tv_nsec) + ':' + QByteArray::number(s.st_ctim.tv_sec)
        + ':' + QByteArray::number(s.st_ctim.tv_nsec);
}

static std::shared_ptr<Gpx> loadManagedFilterSource(const QString &directory, const QString &name,
                                                     QByteArray &identity)
{
    const int parent = openManagedFilterSource(directory, name);
    if (parent < 0)
        return {};
    identity = filterSourceIdentity(parent);
    QFile input;
    if (!input.open(parent, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(parent);
        return {};
    }
    const auto source = Gpx::loadFrom(input);
    if (filterSourceIdentity(input.handle()) != identity)
        return {};
    return source;
}

bool FilteredTrackDisplay::refresh(const QString &directory, const QList<Request> &requests)
{
    ++m_generation;
    const bool hadResults = !m_results.isEmpty();
    m_results.clear();
    m_directory = directory;
    m_requests = requests;
    return hadResults;
}

void FilteredTrackDisplay::start()
{
    if (m_running || m_requests.isEmpty())
        return;
    const auto requests = m_requests;
    const auto generation = m_generation;
    m_running = true;
    const auto directory = QFileInfo(m_directory).canonicalFilePath();
    const auto testHook = m_testHook;
    const auto loadedTestHook = m_loadedTestHook;
    auto *watcher = new QFutureWatcher<FilterResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation, directory] {
        auto result = watcher->result();
        watcher->deleteLater();
        m_running = false;
        if (generation != m_generation) {
            start();
            return;
        }
        const bool sameRoot = !directory.isEmpty() && QFileInfo(m_directory).canonicalFilePath() == directory;
        for (auto it = result.second.cbegin(); it != result.second.cend(); ++it) {
            const int fd = sameRoot ? openManagedFilterSource(directory, it.key()) : -1;
            const auto identity = filterSourceIdentity(fd);
            if (fd >= 0)
                ::close(fd);
            if (identity.isEmpty() || identity != it.value())
                result.first.remove(it.key());
        }
        m_results = result.first;
        const auto notify = publish;
        if (notify)
            notify();
    });
    static auto *pool = [] { auto *p = new QThreadPool; p->setMaxThreadCount(2); return p; }();
    watcher->setFuture(QtConcurrent::run(pool, [directory, requests, testHook, loadedTestHook] {
        if (testHook)
            testHook();
        FilterResult result;
        for (const auto &request : requests) {
            QList<Tracks::Segment> segments;
            const auto options = TrackFilter::parseOptions(request.options);
            QByteArray identity;
            const auto source = loadManagedFilterSource(directory, request.file, identity);
            if (loadedTestHook)
                loadedTestHook();
            if (options && source) {
                const auto filtered = TrackFilter::apply(*source, *options);
                TrackAnalysis analysis;
                QList<OsmAnd::Ref<Gpx::WptPt>> joined;
                QList<int> joinedOriginalIndices;
                QList<RouteInfoRange> joinedRouteInfo;
                bool joinedRouteInfoComplete = true;
                int sourceSegmentIndex = 0;
                int sourceOffset = 0;
                int routeSegmentIndex = 0;
                QList<OsmAnd::Ref<Gpx::TrkSegment>> sourceSegments;
                for (const auto &track : source->tracks)
                    for (const auto &segment : track->segments)
                        sourceSegments.append(segment);
                for (const auto &track : filtered.document->tracks)
                    for (const auto &segment : track->segments) {
                        // Filtered points retain their source object identity. Recover
                        // their original indices before decoding indexed route metadata.
                        while (sourceSegmentIndex < sourceSegments.size()) {
                            const auto &candidate = sourceSegments.at(sourceSegmentIndex);
                            if (!segment->points.isEmpty() && candidate->points.contains(segment->points.first()))
                                break;
                            if (!candidate->points.isEmpty()) {
                                ++routeSegmentIndex;
                                joinedRouteInfoComplete = false;
                            }
                            sourceOffset += candidate->points.size();
                            ++sourceSegmentIndex;
                        }
                        if (sourceSegmentIndex >= sourceSegments.size())
                            continue;
                        const auto &original = sourceSegments.at(sourceSegmentIndex);
                        QList<int> indices;
                        int searchFrom = 0;
                        for (const auto &point : segment->points) {
                            const int index = original->points.indexOf(point, searchFrom);
                            if (index < 0) {
                                indices.clear();
                                break;
                            }
                            indices.append(index);
                            searchFrom = index + 1;
                        }
                        QList<int> routePointIndexes;
                        if (routeSegmentIndex < source->routes.size() && source->routes.at(routeSegmentIndex))
                            routePointIndexes = RouteInfoSegments::routePointIndexes(source->routes.at(routeSegmentIndex)->points);
                        const auto routeInfo = RouteInfoSegments::decode(*original, routePointIndexes);
                        const auto previousCount = segments.size();
                        joined.append(segment->points);
                        appendSegments(segments, analysis, segment->points, gpxColor(*segment, gpxColor(*track, 0)), {});
                        for (auto i = previousCount; i < segments.size(); ++i) {
                            auto &rendered = segments[i];
                            if (indices.size() != segment->points.size())
                                continue;
                            for (auto &index : rendered.originalIndices)
                                index = indices.at(index);
                            for (auto &index : rendered.originalFirstIndices)
                                index = indices.at(index);
                            if (routeInfo)
                                rendered.routeInfo = *routeInfo;
                        }
                        if (!joinedOriginalIndices.isEmpty() && !segment->points.isEmpty()) {
                            const auto &a = joined.at(joined.size() - segment->points.size() - 1)->position;
                            const auto &b = segment->points.first()->position;
                            if (a.latitude != b.latitude || a.longitude != b.longitude)
                                joinedRouteInfoComplete = false;
                        }
                        if (indices.size() != segment->points.size()
                            || !RouteInfoSegments::appendCovered(joinedRouteInfo, routeInfo,
                                                                  original->points.size(), sourceOffset))
                            joinedRouteInfoComplete = false;
                        for (int index : indices)
                            joinedOriginalIndices.append(sourceOffset + index);
                        sourceOffset += original->points.size();
                        if (!original->points.isEmpty())
                            ++routeSegmentIndex;
                        ++sourceSegmentIndex;
                    }
                if (request.joined && segments.size() > 1) {
                    segments.clear();
                    analysis = {};
                    appendSegments(segments, analysis, joined, gpxColor(*filtered.document, 0), {});
                    for (auto &rendered : segments) {
                        if (joinedOriginalIndices.size() != joined.size())
                            continue;
                        for (auto &index : rendered.originalIndices)
                            index = joinedOriginalIndices.at(index);
                        for (auto &index : rendered.originalFirstIndices)
                            index = joinedOriginalIndices.at(index);
                        if (joinedRouteInfoComplete)
                            rendered.routeInfo = joinedRouteInfo;
                    }
                }
                bool hasTrackPoints = false;
                for (const auto &track : source->tracks)
                    for (const auto &segment : track->segments)
                        hasTrackPoints |= !segment->points.isEmpty();
                if (!hasTrackPoints) {
                    analysis = {};
                    for (const auto &route : filtered.document->routes)
                        appendSegments(segments, analysis, route->points, gpxColor(*route, gpxColor(*filtered.document, 0)), {});
                }
            }
            if (options && source) {
                result.first.insert(request.file, segments);
                result.second.insert(request.file, identity);
            }
        }
        return result;
    }));
}
