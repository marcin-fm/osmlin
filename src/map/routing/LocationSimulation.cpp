#include <OsmAndCore/QtExtensions.h>

#include "map/routing/LocationSimulation.h"

#include "location/MapLocation.h"
#include "routing/RoutePlanner.h"
#include "tracks/recording/TrackRecorder.h"

#include <OsmAndCore/GpxDocument.h>

#include <algorithm>
#include <cmath>
#include <utility>

LocationSimulation::LocationSimulation(RoutePlanner &planner, QPointer<MapLocation> &location, QObject *parent)
    : QObject(parent), m_planner(planner), m_location(location)
{
    m_simulationTimer.setInterval(RouteSimulation::intervalMs);
    connect(&m_simulationTimer, &QTimer::timeout, this, &LocationSimulation::advanceSimulation);
    m_tunnelTimer.setSingleShot(true);
    connect(&m_tunnelTimer, &QTimer::timeout, this, &LocationSimulation::advanceTunnelEstimate);
}

void LocationSimulation::setSimulateNavigation(bool enabled)
{
    if (m_simulateNavigation == enabled || m_planner.guiding())
        return;
    m_simulateNavigation = enabled;
    emit simulateNavigationChanged();
}

void LocationSimulation::setMode(RouteSimulation::Mode mode)
{
    if (mode == m_mode || mode < RouteSimulation::FastPreview || mode > RouteSimulation::Realistic
        || m_planner.guiding())
        return;
    m_mode = mode;
    emit modeChanged();
}

void LocationSimulation::setSpeed(int speedKmh)
{
    speedKmh = std::clamp(speedKmh, RouteSimulation::minimumSpeedKmh, RouteSimulation::maximumSpeedKmh);
    if (speedKmh == m_speed || m_planner.guiding())
        return;
    m_speed = speedKmh;
    emit speedChanged();
}

void LocationSimulation::guidanceStarted()
{
    if (!m_planner.guiding() || !m_location || m_gpxActive)
        return;
    if (m_simulateNavigation) {
        m_planner.setSimulatedNavigation(true);
        const auto edgeSpeeds = m_mode == RouteSimulation::Realistic ? m_planner.simulationSpeeds() : QList<double>();
        m_simulation.start(m_planner.points(), m_mode, m_speed, edgeSpeeds, m_planner.simulationTrafficLights());
        const auto generation = ++m_simulationGeneration;
        const QPointer<LocationSimulation> self(this);
        m_simulationStarting = true;
        m_location->beginSimulation();
        if (!self || generation != m_simulationGeneration)
            return;
        m_simulationStarting = false;
        m_simulationTimer.start();
        advanceSimulation();
    } else {
        const QPointer<LocationSimulation> self(this);
        const QPointer<MapLocation> location = m_location;
        m_planner.updatePosition(m_location->fix());
        if (!self || !location || m_location != location || !m_planner.guiding())
            return;
        if (RoutePlanner::isRoutingFixAccurate(location->fix()))
            startTunnelEstimate();
        if (self && location && m_location == location && m_planner.guiding())
            location->recenter();
    }
}

void LocationSimulation::guidanceChanged()
{
    if (m_planner.guiding())
        return;
    const auto generation = m_simulationGeneration;
    const QPointer<LocationSimulation> self(this);
    stopTunnelEstimate();
    if (!self || generation != m_simulationGeneration || m_planner.guiding())
        return;
    if (!m_gpxActive && m_planner.guidancePaused()) {
        if (m_simulationStarting) {
            ++m_simulationGeneration;
            m_simulationStarting = false;
            m_simulationPaused = true;
            return;
        }
        m_simulationPaused = m_simulationPaused || m_simulationTimer.isActive();
        m_simulationTimer.stop();
    } else if (!m_gpxActive) {
        stop();
    }
}

void LocationSimulation::guidanceResumed()
{
    if (!m_planner.guiding())
        return;
    if (m_simulationPaused) {
        m_simulationPaused = false;
        m_simulationTimer.start();
    } else if (m_location) {
        const QPointer<LocationSimulation> self(this);
        const QPointer<MapLocation> location = m_location;
        if (RoutePlanner::isRoutingFixAccurate(location->fix()))
            startTunnelEstimate();
        if (self && location && m_location == location && m_planner.guiding())
            location->recenter();
    }
}

void LocationSimulation::guidanceRouteChanged()
{
    if (m_gpxActive || (!m_simulationTimer.isActive() && !m_simulationPaused))
        return;
    const auto edgeSpeeds = m_mode == RouteSimulation::Realistic ? m_planner.simulationSpeeds() : QList<double>();
    m_simulation.start(m_planner.points(), m_mode, m_speed, edgeSpeeds, m_planner.simulationTrafficLights());
}

bool LocationSimulation::locationAboutToChange()
{
    const auto generation = m_simulationGeneration;
    const QPointer<MapLocation> location = m_location;
    const QPointer<LocationSimulation> self(this);
    stopTunnelEstimate();
    if (!self || generation != m_simulationGeneration || location != m_location)
        return false;
    if (m_gpxActive)
        stopGpx();
    else if (m_simulationStarting || m_simulationTimer.isActive() || m_simulationPaused)
        m_planner.stopGuidance();
    // A shutdown notification can synchronously start another session on the
    // old location. That newer session wins over this older replacement.
    return self && location == m_location && !m_gpxActive
        && !m_simulationStarting && !m_simulationTimer.isActive() && !m_simulationPaused;
}

void LocationSimulation::locationDestroyed()
{
    if (m_gpxActive)
        stopGpx();
    else if (m_simulationStarting || m_simulationTimer.isActive() || m_simulationPaused)
        m_planner.stopGuidance();
}

void LocationSimulation::advanceSimulation()
{
    if (m_gpxActive) {
        const auto generation = m_simulationGeneration;
        const QPointer<LocationSimulation> self(this);
        if (!m_gpxRecordedTime) {
            auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
            if (!fix.isValid()) {
                stopGpx();
                return;
            }
            if (fix.hasAttribute(QGeoPositionInfo::GroundSpeed))
                fix.setAttribute(QGeoPositionInfo::GroundSpeed,
                                 fix.attribute(QGeoPositionInfo::GroundSpeed) * m_gpxSpeedup);
            // The first GPX point seeds the synthetic approach. Later
            // interpolation retains the provenance of the reached vertex.
            m_location->setSimulatedFix(fix, m_simulation.reachedSecondPoint());
            if (self && generation == m_simulationGeneration)
                m_simulationTimer.start(std::max(1, int(RouteSimulation::intervalMs / m_gpxSpeedup)));
            return;
        }
        if (m_gpxIndex >= m_gpxPoints.size()) {
            stopGpx();
            return;
        }
        const auto fix = m_gpxPoints.at(m_gpxIndex++);
        auto prepared = RouteSimulation::prepareTimedGpxFix(
            fix,
            m_gpxIndex > 1 ? &m_gpxPoints.at(m_gpxIndex - 2) : nullptr,
            m_gpxIndex < m_gpxPoints.size() ? &m_gpxPoints.at(m_gpxIndex) : nullptr,
            m_gpxSpeedup);
        prepared.fix.setTimestamp(QDateTime::currentDateTimeUtc());
        m_location->setSimulatedFix(prepared.fix);
        if (self && generation == m_simulationGeneration)
            m_simulationTimer.start(std::max(1, int(prepared.intervalMs / m_gpxSpeedup)));
        return;
    }
    const auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
    if (m_location && fix.isValid())
        m_location->setSimulatedFix(fix);
    else
        m_planner.stopGuidance();
}

bool LocationSimulation::startGpx(const QUrl &file, double speedup, int cutoffMeters,
                                  bool currentRecording, TrackRecorder *recorder)
{
    if (!m_location || !std::isfinite(speedup) || speedup < 1 || speedup > 8 || cutoffMeters < 0)
        return false;
    QList<QGeoPositionInfo> points;
    if (currentRecording) {
        if (!recorder)
            return false;
        points = recorder->recordedPositions();
    } else {
        if (!file.isLocalFile())
            return false;
        const auto document = OsmAnd::GpxDocument::loadFrom(file.toLocalFile());
        if (!document)
            return false;
        for (const auto &track : document->tracks)
            for (const auto &segment : track->segments)
                for (const auto &point : segment->points) {
                    QGeoCoordinate coordinate(point->position.latitude, point->position.longitude);
                    if (!coordinate.isValid())
                        continue;
                    if (std::isfinite(point->elevation))
                        coordinate.setAltitude(point->elevation);
                    QGeoPositionInfo fix(coordinate, point->timestamp);
                    if (std::isfinite(point->speed) && point->speed > 0)
                        fix.setAttribute(QGeoPositionInfo::GroundSpeed, point->speed);
                    if (std::isfinite(point->heading) && point->heading >= 0 && point->heading < 360)
                        fix.setAttribute(QGeoPositionInfo::Direction, point->heading);
                    if (std::isfinite(point->horizontalDilutionOfPrecision)
                        && point->horizontalDilutionOfPrecision >= 0)
                        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, point->horizontalDilutionOfPrecision);
                    points.append(fix);
                }
    }
    double distance = 0;
    qsizetype first = 0;
    while (first + 1 < points.size() && distance < cutoffMeters) {
        distance += points.at(first).coordinate().distanceTo(points.at(first + 1).coordinate());
        ++first;
    }
    points.remove(0, first);
    if (points.size() < 2)
        return false;
    const auto previousGeneration = m_simulationGeneration;
    const QPointer<LocationSimulation> self(this);
    const bool hadSession = m_gpxActive || m_simulationStarting
        || m_simulationTimer.isActive() || m_simulationPaused;
    stop();
    // A stop notification may synchronously install another session.
    if (!self || m_simulationGeneration != previousGeneration + (hadSession ? 1 : 0))
        return true;
    if (!m_location)
        return false;
    m_gpxPoints = std::move(points);
    m_gpxIndex = 0;
    m_gpxSpeedup = speedup;
    m_gpxRecordedTime = m_gpxPoints.constFirst().timestamp().isValid()
        && m_gpxPoints.constFirst().timestamp().toMSecsSinceEpoch() != 0;
    if (m_gpxRecordedTime)
        m_gpxIndex = 1;
    if (!m_gpxRecordedTime) {
        QList<QPointF> path;
        path.reserve(m_gpxPoints.size());
        for (const auto &fix : std::as_const(m_gpxPoints))
            path.append({fix.coordinate().longitude(), fix.coordinate().latitude()});
        m_simulation.start(path, m_mode, m_speed);
    }
    const auto generation = ++m_simulationGeneration;
    m_gpxActive = true;
    emit gpxActiveChanged();
    if (!self || generation != m_simulationGeneration || !m_location)
        return true;
    m_location->beginSimulation(MapLocation::SimulationSource::Gpx);
    if (!self || generation != m_simulationGeneration || !m_location)
        return true;
    advanceSimulation();
    return true;
}

void LocationSimulation::stopGpx()
{
    if (!m_gpxActive)
        return;
    const auto generation = ++m_simulationGeneration;
    const QPointer<LocationSimulation> self(this);
    m_gpxActive = false;
    m_gpxPoints.clear();
    m_simulationTimer.stop();
    m_simulationTimer.setInterval(RouteSimulation::intervalMs);
    if (m_location)
        m_location->endSimulation();
    if (self && generation == m_simulationGeneration)
        emit gpxActiveChanged();
}

void LocationSimulation::startTunnelEstimate()
{
    ++m_tunnelGeneration;
    m_tunnelTimer.stop();
    if (!m_location || !m_planner.guiding() || m_gpxActive || m_simulationStarting || m_simulationTimer.isActive()
        || !m_planner.estimateTunnelPosition(2000).isValid())
        return;
    m_tunnelFixAge.restart();
    m_tunnelTimer.start(2000);
}

void LocationSimulation::advanceTunnelEstimate()
{
    // Android checks the last observed position again before starting its
    // tunnel simulation, even if the newer observation is inaccurate.
    if (!m_planner.tunnelEstimateActive() && m_planner.hasNewerGpsObservation()) {
        stopTunnelEstimate();
        return;
    }
    const auto estimate = m_planner.estimateTunnelPosition(std::max<qint64>(2000, m_tunnelFixAge.elapsed()));
    if (!m_location || !estimate.isValid()) {
        stopTunnelEstimate();
        return;
    }
    const auto generation = m_tunnelGeneration;
    const QPointer<LocationSimulation> self(this);
    m_location->setEstimatedFix(estimate);
    if (self && generation == m_tunnelGeneration)
        m_tunnelTimer.start(600);
}

void LocationSimulation::stopTunnelEstimate()
{
    ++m_tunnelGeneration;
    m_tunnelTimer.stop();
    m_planner.endTunnelEstimate();
    if (m_location)
        m_location->clearEstimatedFix();
}

void LocationSimulation::stop()
{
    if (m_gpxActive) {
        stopGpx();
        return;
    }
    if (!m_simulationStarting && !m_simulationTimer.isActive() && !m_simulationPaused)
        return;
    ++m_simulationGeneration;
    m_simulationStarting = false;
    m_simulationPaused = false;
    m_simulationTimer.stop();
    m_planner.setSimulatedNavigation(false);
    m_simulation.start({});
    if (m_location)
        m_location->endSimulation();
}
