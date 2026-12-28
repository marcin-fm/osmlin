#include "routing/RoutePlanner.h"

#include "routing/RouteProvider.h"
#include "desktop/GeoLink.h"

#include <QSettings>

#include <algorithm>

void RoutePlanner::beginLinkedRoute(const NavigationLink &link, const QGeoPositionInfo &fix)
{
    if (!resetNavigation(Reset::Clear))
        return;
    if (RouteProvider::supportsProfile(link.profile)) {
        setProfile(link.profile);
        applyLinkedRoutingParameters(link);
    }
    m_planning.targets.chooseEnd({link.end.longitude(), link.end.latitude()});
    if (link.end.isValid())
        emit navigationTargetSelected(m_planning.targets.end());
    if (!publicTransport()) {
        for (const auto &stop : link.stops) {
            m_planning.targets.appendWaypoint({stop.longitude(), stop.latitude()});
            if (stop.isValid())
                emit navigationTargetSelected({stop.longitude(), stop.latitude()});
        }
        if (!m_planning.targets.allStops().isEmpty())
            emit stopsChanged();
    }
    setState(PickStart);
    emit nextTargetChanged();
    const auto start = link.start.isValid() ? link.start : fix.coordinate();
    if (start.isValid())
        choosePoint({start.longitude(), start.latitude()});
    else
        m_waitingForLinkedRouteFix = true;
}

void RoutePlanner::applyLinkedRoutingParameters(const NavigationLink &link)
{
    if (link.parameters.isEmpty() || m_routingOptions.parameters(m_profileTransaction.router()).isEmpty())
        return;

    m_routingOptions.clearLinkedOverrides(m_profileTransaction.router(), m_settings);

    for (const auto &[id, value] : link.parameters) {
        if (id == link.profile)
            continue;
        // A setter can synchronously change the profile or reload the options.
        // Resolve each parameter against the live profile after that callback.
        const auto parameters = m_routingOptions.parameters(m_profileTransaction.router());
        const auto parameter = std::find_if(parameters.cbegin(), parameters.cend(),
                                            [&id](const auto &entry) { return entry.id == id; });
        if (parameter == parameters.cend())
            continue;
        if (parameter->dimensionDefault) {
            bool ok = false;
            const double dimension = value.toDouble(&ok);
            if (ok)
                setRoutingDimension(id, dimension);
        } else if (!parameter->choices.isEmpty()) {
            setRoutingChoice(id, value);
        } else {
            const bool enabled = value != QLatin1String("false");
            m_routingOptions.setLinkedSwitch(m_profileTransaction.router(), *parameter, enabled, m_settings);
        }
    }
    emit routingOptionsChanged();
}
