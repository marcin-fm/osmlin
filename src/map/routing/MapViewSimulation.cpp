#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "map/routing/LocationSimulation.h"
#include "tracks/recording/TrackRecorder.h"

bool MapView::simulateNavigation() const
{
    return m_locationSimulation->simulateNavigation();
}

void MapView::setSimulateNavigation(bool enabled)
{
    m_locationSimulation->setSimulateNavigation(enabled);
}

MapView::SimulationMode MapView::simulationMode() const
{
    return SimulationMode(m_locationSimulation->mode());
}

void MapView::setSimulationMode(SimulationMode mode)
{
    m_locationSimulation->setMode(RouteSimulation::Mode(mode));
}

int MapView::simulationSpeed() const
{
    return m_locationSimulation->speed();
}

void MapView::setSimulationSpeed(int speedKmh)
{
    m_locationSimulation->setSpeed(speedKmh);
}

bool MapView::gpxSimulationActive() const
{
    return m_locationSimulation->gpxActive();
}

bool MapView::startGpxSimulation(const QUrl &file, double speedup, int cutoffMeters, bool currentRecording)
{
    return m_locationSimulation->startGpx(file, speedup, cutoffMeters, currentRecording, m_recorder);
}

void MapView::stopGpxSimulation()
{
    m_locationSimulation->stopGpx();
}

void MapView::advanceSimulation()
{
    m_locationSimulation->advanceSimulation();
}

void MapView::startTunnelEstimate()
{
    m_locationSimulation->startTunnelEstimate();
}

void MapView::advanceTunnelEstimate()
{
    m_locationSimulation->advanceTunnelEstimate();
}

void MapView::stopTunnelEstimate()
{
    m_locationSimulation->stopTunnelEstimate();
}
