#include <OsmAndCore/QtExtensions.h>

#include "MeasurementApproximation.h"

#include <QtConcurrentRun>
#include <utility>

MeasurementApproximation::MeasurementApproximation(Function function)
    : m_function(function ? std::move(function) : Function(RouteProvider::approximateTrack))
{
    m_timer.setInterval(150);
    connect(&m_timer, &QTimer::timeout, this, &MeasurementApproximation::progressChanged);
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        const auto result = m_worker.result();
        m_running = false;
        m_timer.stop();
        const bool current = result.revision == m_revision
            && result.routerGeneration == RouteProvider::pluginRouterGeneration();
        emit finished(result, current);
    });
}

MeasurementApproximation::~MeasurementApproximation()
{
    cancel();
    waitForFinished();
}

void MeasurementApproximation::cancel()
{
    if (m_progress)
        m_progress->cancelled.store(true);
    ++m_revision;
}

void MeasurementApproximation::waitForFinished()
{
    m_worker.waitForFinished();
}

double MeasurementApproximation::progress() const
{
    return m_progress ? m_progress->fraction.load() : 0;
}

void MeasurementApproximation::start(Request request)
{
    Q_ASSERT(!m_running);
    m_running = true;
    m_progress = std::make_shared<RouteProvider::ApproximationProgress>();
    m_timer.start();
    const int revision = ++m_revision;
    m_worker.setFuture(QtConcurrent::run([request = std::move(request), revision,
                                          progress = m_progress, approximation = m_function] {
        Result result;
        result.revision = revision;
        result.routerGeneration = request.routerGeneration;
        QString unmatchedError;
        bool hasMatch = false;
        for (qsizetype i = 0; i < request.paths.size(); ++i) {
            const auto &path = request.paths.at(i);
            if (progress->cancelled.load())
                return result;
            progress->segmentOffset.store(float(i) / float(request.paths.size()));
            progress->segmentScale.store(1.0f / float(request.paths.size()));
            progress->fraction.store(float(i) / float(request.paths.size()));
            if (path.size() == 1) {
                result.segments.append(RouteProvider::Route{});
                continue;
            }
            auto route = approximation(request.maps, path, request.router, request.distance, request.options, progress);
            if (route.approximationUnmatched) {
                unmatchedError = route.error;
                result.segments.append(RouteProvider::Route{});
                continue;
            }
            if (!route.error.isEmpty()) {
                result.error = route.error;
                result.segments.clear();
                return result;
            }
            hasMatch = true;
            result.segments.append(std::move(route));
        }
        if (!hasMatch) {
            result.error = unmatchedError;
            result.segments.clear();
        }
        progress->fraction.store(1);
        return result;
    }));
}
