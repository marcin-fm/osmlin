#include "RouteOverview.h"

#include "RouteDuration.h"

#include <algorithm>
#include <QCoreApplication>

namespace RoutePresentation
{
QString summary(const RouteProvider::Route &route, const RouteProvider::TransitItinerary *itinerary,
                UnitFormatter::DistanceUnit unit)
{
    if (itinerary)
        return QCoreApplication::translate("RoutePlanner", "%1 · %2 walking · %n transfer(s)", nullptr,
                                           itinerary->transfers)
            .arg(formatDuration(itinerary->duration), UnitFormatter::distance(itinerary->walkingDistance, unit));
    if (route.points.isEmpty())
        return {};
    return QCoreApplication::translate("RoutePlanner", "%1 · %2")
        .arg(UnitFormatter::distance(route.distance, unit), formatDuration(route.duration));
}

QVariantList steps(const RouteProvider::Route &route, UnitFormatter::DistanceUnit unit)
{
    QVariantList result;
    const auto edgeCount = route.edgeTimes.size();
    for (qsizetype i = 0; i < route.steps.size(); ++i) {
        const auto &step = route.steps.at(i);
        const auto first = std::clamp(step.pointIndex, qsizetype(0), edgeCount);
        const auto last = i + 1 < route.steps.size()
            ? std::clamp(route.steps.at(i + 1).pointIndex, first, edgeCount)
            : edgeCount;
        double duration = 0;
        for (auto edge = first; edge < last; ++edge)
            duration += route.edgeTimes.at(edge);
        const auto description = duration < 60
            ? QCoreApplication::translate("RoutePlanner", "%n sec", nullptr, qRound(duration))
            : formatDuration(duration);
        result.append(QVariantMap{
            {QStringLiteral("location"), step.location},
            {QStringLiteral("instruction"), step.instruction},
            {QStringLiteral("distance"), step.distance},
            {QStringLiteral("duration"), duration},
            {QStringLiteral("description"), step.distance > 0
                ? QCoreApplication::translate("RoutePlanner", "%1 · %2")
                    .arg(UnitFormatter::distance(step.distance, unit), description)
                : description},
            {QStringLiteral("caption"), QCoreApplication::translate("RoutePlanner", "%1 · %2")
                .arg(step.instruction, description)}
        });
    }
    return result;
}

}
