#include "RoutingProfileTransaction.h"

#include "ApplicationRoutingSelection.h"

QString RoutingProfileTransaction::matching(const ApplicationProfiles *profiles, const QString &router,
                                             const QString &requestedId) const
{
    return profiles ? ApplicationRoutingSelection::matching(
        ApplicationRoutingSelection::supported(profiles), router,
        requestedId.isEmpty() ? m_selection : requestedId, profiles->active()) : QString();
}
