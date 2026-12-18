#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"

#include <OsmAndCore/GpxDocument.h>

#include <algorithm>
#include <cmath>
#include <utility>

bool MapView::simulateNavigation() const
{
    return m_simulateNavigation;
}

void MapView::setSimulateNavigation(bool enabled)
{
    if (m_simulateNavigation == enabled || m_routePlanner.guiding())
        return;
    m_simulateNavigation = enabled;
    emit simulateNavigationChanged();
}

MapView::SimulationMode MapView::simulationMode() const
{
    return m_simulationMode;
}

void MapView::setSimulationMode(SimulationMode mode)
{
    if (mode == m_simulationMode || mode < FastPreview || mode > Realistic || m_routePlanner.guiding())
        return;
    m_simulationMode = mode;
    emit simulationModeChanged();
}

int MapView::simulationSpeed() const
{
    return m_simulationSpeed;
}

void MapView::setSimulationSpeed(int speedKmh)
{
    speedKmh = std::clamp(speedKmh, RouteSimulation::minimumSpeedKmh, RouteSimulation::maximumSpeedKmh);
    if (speedKmh == m_simulationSpeed || m_routePlanner.guiding())
        return;
    m_simulationSpeed = speedKmh;
    emit simulationSpeedChanged();
}

void MapView::advanceSimulation()
{
    if (m_gpxSimulationActive) {
        if (!m_gpxSimulationRecordedTime) {
            auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
            if (!fix.isValid()) {
                stopGpxSimulation();
                return;
            }
            if (fix.hasAttribute(QGeoPositionInfo::GroundSpeed))
                fix.setAttribute(QGeoPositionInfo::GroundSpeed,
                                 fix.attribute(QGeoPositionInfo::GroundSpeed) * m_gpxSimulationSpeedup);
            // The first GPX point seeds the synthetic approach. Later
            // interpolation retains the provenance of the reached vertex.
            m_location->setSimulatedFix(fix, m_simulation.reachedSecondPoint());
            m_simulationTimer.start(std::max(1, int(RouteSimulation::intervalMs / m_gpxSimulationSpeedup)));
            return;
        }
        if (m_gpxSimulationIndex >= m_gpxSimulationPoints.size()) {
            stopGpxSimulation();
            return;
        }
        const auto fix = m_gpxSimulationPoints.at(m_gpxSimulationIndex++);
        auto prepared = RouteSimulation::prepareTimedGpxFix(
            fix,
            m_gpxSimulationIndex > 1 ? &m_gpxSimulationPoints.at(m_gpxSimulationIndex - 2) : nullptr,
            m_gpxSimulationIndex < m_gpxSimulationPoints.size()
                ? &m_gpxSimulationPoints.at(m_gpxSimulationIndex) : nullptr,
            m_gpxSimulationSpeedup);
        prepared.fix.setTimestamp(QDateTime::currentDateTimeUtc());
        m_location->setSimulatedFix(prepared.fix);
        m_simulationTimer.start(std::max(1, int(prepared.intervalMs / m_gpxSimulationSpeedup)));
        return;
    }
    const auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
    if (m_location && fix.isValid())
        m_location->setSimulatedFix(fix);
    else
        m_routePlanner.stopGuidance();
}

bool MapView::startGpxSimulation(const QUrl &file, double speedup, int cutoffMeters, bool currentRecording)
{
    if (!m_location || !std::isfinite(speedup) || speedup < 1 || speedup > 8
        || cutoffMeters < 0)
        return false;
    QList<QGeoPositionInfo> points;
    if (currentRecording) {
        if (!m_recorder)
            return false;
        points = m_recorder->recordedPositions();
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
    stopSimulation();
    m_gpxSimulationPoints = std::move(points);
    m_gpxSimulationIndex = 0;
    m_gpxSimulationSpeedup = speedup;
    m_gpxSimulationRecordedTime = m_gpxSimulationPoints.constFirst().timestamp().isValid()
        && m_gpxSimulationPoints.constFirst().timestamp().toMSecsSinceEpoch() != 0;
    if (m_gpxSimulationRecordedTime)
        m_gpxSimulationIndex = 1; // Use the first point as the previous fix for speed and bearing.
    if (!m_gpxSimulationRecordedTime) {
        QList<QPointF> path;
        path.reserve(m_gpxSimulationPoints.size());
        for (const auto &fix : std::as_const(m_gpxSimulationPoints))
            path.append({fix.coordinate().longitude(), fix.coordinate().latitude()});
        m_simulation.start(path, RouteSimulation::Mode(m_simulationMode), m_simulationSpeed);
    }
    m_gpxSimulationActive = true;
    emit gpxSimulationActiveChanged();
    m_location->beginSimulation(MapLocation::SimulationSource::Gpx);
    advanceSimulation();
    return true;
}

void MapView::stopGpxSimulation()
{
    if (!m_gpxSimulationActive)
        return;
    m_gpxSimulationActive = false;
    m_gpxSimulationPoints.clear();
    m_simulationTimer.stop();
    m_simulationTimer.setInterval(RouteSimulation::intervalMs);
    if (m_location)
        m_location->endSimulation();
    emit gpxSimulationActiveChanged();
}

void MapView::startTunnelEstimate()
{
    m_tunnelTimer.stop();
    if (!m_location || !m_routePlanner.guiding() || m_simulationTimer.isActive()
        || !m_routePlanner.estimateTunnelPosition(2000).isValid())
        return;
    m_tunnelFixAge.restart();
    m_tunnelTimer.start(2000);
}

void MapView::advanceTunnelEstimate()
{
    // Android checks the last observed position again before starting its
    // tunnel simulation, even if the newer observation is inaccurate.
    if (!m_routePlanner.tunnelEstimateActive() && m_routePlanner.hasNewerGpsObservation()) {
        stopTunnelEstimate();
        return;
    }
    const auto estimate = m_routePlanner.estimateTunnelPosition(std::max<qint64>(2000, m_tunnelFixAge.elapsed()));
    if (!m_location || !estimate.isValid()) {
        stopTunnelEstimate();
        return;
    }
    m_location->setEstimatedFix(estimate);
    m_tunnelTimer.start(600);
}

void MapView::stopTunnelEstimate()
{
    m_tunnelTimer.stop();
    m_routePlanner.endTunnelEstimate();
    if (m_location)
        m_location->clearEstimatedFix();
}

void MapView::stopSimulation()
{
    if (m_gpxSimulationActive) {
        stopGpxSimulation();
        return;
    }
    if (!m_simulationTimer.isActive() && !m_simulationPaused)
        return;
    m_simulationPaused = false;
    m_simulationTimer.stop();
    m_routePlanner.setSimulatedNavigation(false);
    m_simulation.start({});
    if (m_location)
        m_location->endSimulation();
}
