#include "routing/RoutePlanner.h"
#include "routing/presentation/RouteDuration.h"

bool RoutePlanner::publicTransport() const
{
    return m_profileTransaction.router() == RouteProvider::transitProfile;
}

QVariantList RoutePlanner::transitChoices() const
{
    QVariantList choices;
    for (const auto &itinerary : m_route.transit) {
        QStringList lines;
        QStringList intervals;
        for (const auto &leg : itinerary.legs) {
            if (!leg.walking()) {
                lines.append(leg.line.isEmpty() ? tr("Transit") : leg.line);
                if (!leg.interval.trimmed().isEmpty())
                    intervals.append(leg.line.isEmpty() ? leg.interval : tr("%1: %2").arg(leg.line, leg.interval));
            }
        }
        auto title = tr("%1 · %2 · %3 walking · %n transfer(s)", nullptr, itinerary.transfers)
                         .arg(lines.join(QStringLiteral(" → ")),
                              RoutePresentation::formatDuration(itinerary.duration),
                              formatDistance(itinerary.walkingDistance));
        if (!intervals.isEmpty())
            title += tr(" · Interval: %1").arg(intervals.join(QStringLiteral(", ")));
        choices.append(QVariantMap{
            {QStringLiteral("title"), title},
            {QStringLiteral("intervals"), intervals.join(QStringLiteral(", "))},
            {QStringLiteral("transfers"), itinerary.transfers},
            {QStringLiteral("duration"), itinerary.duration},
            {QStringLiteral("walkingDistance"), itinerary.walkingDistance}
        });
    }
    return choices;
}

QVariantList RoutePlanner::transitLegs() const
{
    QVariantList legs;
    const auto *itinerary = transitItinerary();
    if (!itinerary)
        return legs;
    for (const auto &leg : itinerary->legs) {
        QString title;
        QString description;
        QVariantList stops;
        for (qsizetype i = 0; i < leg.stopLocations.size(); ++i) {
            stops.append(QVariantMap{
                {QStringLiteral("name"), i < leg.stopNames.size() ? leg.stopNames.at(i) : QString()},
                {QStringLiteral("location"), leg.stopLocations.at(i)}
            });
        }
        if (leg.walking()) {
            title = leg.to.isEmpty() ? tr("Walk to destination") : tr("Walk to %1").arg(leg.to);
            description = leg.estimated
                ? tr("%1 · %2 · estimated").arg(
                      formatDistance(leg.distance), RoutePresentation::formatDuration(leg.duration))
                : tr("%1 · %2").arg(formatDistance(leg.distance),
                                    RoutePresentation::formatDuration(leg.duration));
        } else {
            QString vehicle = tr("Transit");
            if (leg.type == QLatin1String("bus") || leg.type == QLatin1String("trolleybus"))
                vehicle = tr("Bus");
            else if (leg.type == QLatin1String("tram"))
                vehicle = tr("Tram");
            else if (leg.type == QLatin1String("train") || leg.type == QLatin1String("light_rail"))
                vehicle = tr("Train");
            else if (leg.type == QLatin1String("subway"))
                vehicle = tr("Subway");
            else if (leg.type == QLatin1String("ferry"))
                vehicle = tr("Ferry");
            title = leg.line.isEmpty() ? vehicle : tr("%1 %2").arg(vehicle, leg.line);
            description = tr("%1 → %2 · %n stop(s)", nullptr, leg.stops).arg(leg.from, leg.to);
            if (leg.transferTime > 0)
                description += tr(" · Change: %1 estimated").arg(
                    RoutePresentation::formatDuration(leg.transferTime));
            if (!leg.interval.trimmed().isEmpty())
                description += tr(" · Interval: %1").arg(leg.interval);
            description += tr(" · Departure times unavailable");
            if (leg.estimated)
                description += tr(" · Route geometry unavailable; map line is approximate");
            description += tr(" · %1").arg(RoutePresentation::formatDuration(leg.duration));
        }
        legs.append(QVariantMap{
            {QStringLiteral("title"), title}, {QStringLiteral("description"), description},
            {QStringLiteral("location"), leg.start}, {QStringLiteral("walking"), leg.walking()},
            {QStringLiteral("interval"), leg.interval}, {QStringLiteral("transferTime"), leg.transferTime},
            {QStringLiteral("estimated"), leg.estimated},
            {QStringLiteral("stops"), stops}
        });
    }
    return legs;
}

int RoutePlanner::transitIndex() const
{
    return m_transitIndex;
}

void RoutePlanner::setTransitIndex(int index)
{
    if (index < 0 || index >= m_route.transit.size() || index == m_transitIndex)
        return;
    m_transitIndex = index;
    emit routeChanged();
}

const RouteProvider::TransitItinerary *RoutePlanner::transitItinerary() const
{
    return m_state == Ready && publicTransport() && m_transitIndex >= 0
        && m_transitIndex < m_route.transit.size() ? &m_route.transit.at(m_transitIndex) : nullptr;
}
