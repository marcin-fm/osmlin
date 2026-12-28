#include "RoutingProfileTransaction.h"

#include "ApplicationRoutingSelection.h"

#include <QSettings>

static QString preferenceKey()
{
    return QStringLiteral("routing/selectedApplicationProfile");
}

QString RoutingProfileTransaction::matching(const ApplicationProfiles *profiles, const QString &router,
                                             const QString &requestedId) const
{
    return profiles ? ApplicationRoutingSelection::matching(
        ApplicationRoutingSelection::supported(profiles), router,
        requestedId.isEmpty() ? m_selection : requestedId, profiles->active()) : QString();
}

void RoutingProfileTransaction::persistSelection(QSettings *settings) const
{
    if (settings)
        settings->setValue(preferenceKey(), m_selection);
}

quint64 RoutingProfileTransaction::clearSelection(QSettings *settings, bool removePreference)
{
    ++m_requestRevision;
    const auto revision = ++m_selectionRevision;
    m_selection.clear();
    if (settings && removePreference)
        settings->remove(preferenceKey());
    return revision;
}

RoutingProfileTransaction::Selection RoutingProfileTransaction::select(const QString &id, bool selecting, quint64 request, QSettings *settings)
{
    const bool changed = id != m_selection;
    const auto selection = changed ? ++m_selectionRevision : m_selectionRevision;
    Selection result{selection, request, m_selection, preference(settings)};
    m_selection = id;
    if (settings && (changed || selecting)) {
        if (id.isEmpty())
            settings->remove(preferenceKey());
        else
            settings->setValue(preferenceKey(), id);
    }
    return result;
}

RoutingProfileTransaction::Settlement RoutingProfileTransaction::settleProvisional(const Selection &selection, const QString &router,
                                                                                   const std::optional<QVariant> &written,
                                                                                   bool publicationChanged, QSettings *settings)
{
    if (selection.revision != m_selectionRevision)
        return Settlement::Superseded;
    if (!requestCurrent(selection.request) && m_router == router)
        return Settlement::Superseded;
    const bool stillWritten = written == preference(settings);
    if (!publicationChanged && stillWritten && requestCurrent(selection.request))
        return Settlement::Continue;
    ++m_requestRevision;
    ++m_selectionRevision;
    m_selection = selection.previousId;
    if (settings && stillWritten) {
        if (selection.previousPreference)
            settings->setValue(preferenceKey(), *selection.previousPreference);
        else
            settings->remove(preferenceKey());
    }
    return Settlement::Withdrawn;
}

std::optional<QVariant> RoutingProfileTransaction::preference(const QSettings *settings)
{
    if (settings && settings->contains(preferenceKey()))
        return settings->value(preferenceKey());
    return std::nullopt;
}
