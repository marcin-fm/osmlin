#pragma once

#include "routing/RouteProvider.h"
#include "settings/ApplicationProfiles.h"

#include <optional>

// Choice policy only. The planner owns persistence, router changes and signal
// delivery, which can synchronously re-enter selection.
namespace ApplicationRoutingSelection {
inline QList<ApplicationProfiles::RoutingChoice> supported(const ApplicationProfiles *profiles)
{
    QList<ApplicationProfiles::RoutingChoice> result;
    if (profiles) {
        for (const auto &choice : profiles->availableRoutingChoices()) {
            if (RouteProvider::supportsProfile(choice.routingProfile))
                result.append(choice);
        }
    }
    return result;
}

inline std::optional<ApplicationProfiles::RoutingChoice> preferred(
    const QList<ApplicationProfiles::RoutingChoice> &choices, const QString &id,
    const QString &active, bool followingTrack)
{
    std::optional<ApplicationProfiles::RoutingChoice> fallback;
    for (const auto &choice : choices) {
        if (followingTrack && choice.routingProfile == RouteProvider::transitProfile)
            continue;
        if (choice.id == id)
            return choice;
        if (!fallback || choice.id == active)
            fallback = choice;
    }
    return fallback;
}

inline QString matching(const QList<ApplicationProfiles::RoutingChoice> &choices,
                        const QString &router, const QString &selected, const QString &active)
{
    QString result;
    for (const auto &choice : choices) {
        if (choice.routingProfile != router)
            continue;
        if (choice.id == selected)
            return choice.id;
        if (result.isEmpty() || choice.id == active)
            result = choice.id;
    }
    return result;
}
}
