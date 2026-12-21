#include "routing/RoutePlanner.h"

#include "routing/RouteProvider.h"
#include "desktop/GeoLink.h"

#include <QSettings>

#include <algorithm>

void RoutePlanner::beginLinkedRoute(const NavigationLink &link, const QGeoPositionInfo &fix)
{
    clear();
    if (RouteProvider::supportsProfile(link.profile)) {
        setProfile(link.profile);
        applyLinkedRoutingParameters(link);
    }
    m_end = {link.end.longitude(), link.end.latitude()};
    m_destinationSet = true;
    if (link.end.isValid())
        emit navigationTargetSelected(m_end);
    if (!publicTransport()) {
        for (const auto &stop : link.stops) {
            m_stops.append({stop.longitude(), stop.latitude()});
            if (stop.isValid())
                emit navigationTargetSelected({stop.longitude(), stop.latitude()});
        }
        if (!m_stops.isEmpty())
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
    if (link.parameters.isEmpty() || availableParameters().isEmpty())
        return;

    {
        auto &options = m_routingOptions[m_profile];
        options.switches.clear();
        options.groups.clear();
        options.dimensions.clear();
        options.numericChoices.clear();
    }
    if (m_settings) {
        for (const auto &category : {QStringLiteral("switches"), QStringLiteral("groups"),
                                    QStringLiteral("dimensions"), QStringLiteral("numericChoices")})
            m_settings->remove(QStringLiteral("routing/%1/%2").arg(category, m_profile));
    }

    for (const auto &[id, value] : link.parameters) {
        if (id == link.profile)
            continue;
        // A setter can synchronously change the profile or reload the options.
        // Resolve each parameter against the live profile after that callback.
        const auto parameters = availableParameters();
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
            auto &options = m_routingOptions[m_profile];
            if (enabled == parameter->enabledByDefault)
                options.switches.remove(id);
            else
                options.switches.insert(id, enabled);
            if (m_settings && options.switches.contains(id))
                m_settings->setValue(QStringLiteral("routing/switches/%1/%2").arg(m_profile, id), enabled);
            else if (m_settings)
                m_settings->remove(QStringLiteral("routing/switches/%1/%2").arg(m_profile, id));
        }
    }
    emit routingOptionsChanged();
}
