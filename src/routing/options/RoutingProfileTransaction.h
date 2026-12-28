#pragma once

#include <QString>
#include <QVariant>
#include <optional>

// Owns selection decisions, the selected application ID, router and publication revisions.
// The planner remains responsible for recovery, signals and route calculation.
class QSettings;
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

    void persistSelection(QSettings *settings) const;

    quint64 beginRequest() { return ++m_requestRevision; }
    bool requestCurrent(quint64 revision) const { return revision == m_requestRevision; }
    quint64 routerRevision() const { return m_routerRevision; }
    bool selectionCurrent(quint64 revision) const { return revision == m_selectionRevision; }
    bool selectionNeedsNotification() const { return m_notifiedSelection != m_selectionRevision; }
    void selectionPublished() { m_notifiedSelection = m_selectionRevision; }

    quint64 clearSelection(QSettings *settings, bool removePreference);

    Selection select(const QString &id, bool selecting, quint64 request, QSettings *settings);

    Settlement settleProvisional(const Selection &selection, const QString &router,
                                 const std::optional<QVariant> &written,
                                 bool publicationChanged, QSettings *settings);

    quint64 commitRouter(const QString &router)
    {
        const auto revision = ++m_routerRevision;
        m_router = router;
        return revision;
    }

    static std::optional<QVariant> preference(const QSettings *settings);

private:
    friend class MapViewTest;
    friend class TrackTargetTest;
    quint64 m_requestRevision = 0;
    quint64 m_routerRevision = 0;
    quint64 m_selectionRevision = 0;
    quint64 m_notifiedSelection = 0;
};
