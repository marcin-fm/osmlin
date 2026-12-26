#pragma once

#include <QSettings>
#include <QString>
#include <QVariant>
#include <optional>

// Owns selection decisions, the selected application ID, router and publication revisions.
// The planner remains responsible for recovery, signals and route calculation.
class ApplicationProfiles;
class MapViewTest;
class TrackTargetTest;

class RoutingProfileTransaction
{
private:
    QString m_router = QStringLiteral("car");
    QString m_selection;

public:
    RoutingProfileTransaction() = default;
    RoutingProfileTransaction(const RoutingProfileTransaction &) = delete;
    RoutingProfileTransaction &operator=(const RoutingProfileTransaction &) = delete;

    struct Selection {
        quint64 revision;
        quint64 request;
        QString previousId;
        std::optional<QVariant> previousPreference;
    };

    enum class Settlement { Continue, Superseded, Withdrawn };

    const QString &router() const { return m_router; }
    const QString &selected() const { return m_selection; }
    QString matching(const ApplicationProfiles *profiles, const QString &router,
                     const QString &requestedId) const;

    void persistSelection(QSettings *settings) const
    {
        if (settings)
            settings->setValue(preferenceKey(), m_selection);
    }

    quint64 beginRequest() { return ++m_requestRevision; }
    bool requestCurrent(quint64 revision) const { return revision == m_requestRevision; }
    quint64 routerRevision() const { return m_routerRevision; }
    bool selectionCurrent(quint64 revision) const { return revision == m_selectionRevision; }
    bool selectionNeedsNotification() const { return m_notifiedSelection != m_selectionRevision; }
    void selectionPublished() { m_notifiedSelection = m_selectionRevision; }

    quint64 clearSelection(QSettings *settings, bool removePreference)
    {
        ++m_requestRevision;
        const auto revision = ++m_selectionRevision;
        m_selection.clear();
        if (settings && removePreference)
            settings->remove(preferenceKey());
        return revision;
    }

    Selection select(const QString &id, bool selecting, quint64 request, QSettings *settings)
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

    Settlement settleProvisional(const Selection &selection, const QString &router,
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

    quint64 commitRouter(const QString &router)
    {
        const auto revision = ++m_routerRevision;
        m_router = router;
        return revision;
    }

    static std::optional<QVariant> preference(const QSettings *settings)
    {
        if (settings && settings->contains(preferenceKey()))
            return settings->value(preferenceKey());
        return std::nullopt;
    }

private:
    friend class MapViewTest;
    friend class TrackTargetTest;
    static QString preferenceKey() { return QStringLiteral("routing/selectedApplicationProfile"); }
    quint64 m_requestRevision = 0;
    quint64 m_routerRevision = 0;
    quint64 m_selectionRevision = 0;
    quint64 m_notifiedSelection = 0;
};
