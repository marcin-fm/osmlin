#pragma once

#include <QSet>
#include <QString>
#include <QtGlobal>
#include <functional>

// Transient consent state. Presentation IDs are shared across prompt kinds so
// a late dialog close cannot consume a newer, reentrant request.
class DownloadConsentTransaction
{
public:
    struct Metered {
        std::function<void()> resume;
        quint64 revision = 0;
    };
    struct LowSpace {
        QString id;
        quint64 revision = 0;
        bool batch = false;
        quint64 batchRevision = 0;
        QSet<QString> updates;
    };
    struct Duplicate {
        QString id;
        quint64 revision = 0;
    };

    bool confirmationPending() const;
    bool meteredPending() const { return bool(m_metered.resume); }
    bool meteredConfirmed() const { return m_meteredConfirmed; }
    void confirmMetered() { m_meteredConfirmed = true; }
    void resetMetered() { m_meteredConfirmed = false; }

    quint64 requestMetered(std::function<void()> resume, quint64 revision);
    Metered takeMetered(quint64 presentation);
    quint64 requestLowSpace(const QString &id, quint64 revision);
    quint64 requestLowSpaceBatch(quint64 revision, const QSet<QString> &updates);
    LowSpace takeLowSpace(quint64 presentation);
    quint64 requestDuplicate(const QString &id, quint64 revision);
    Duplicate takeDuplicate(quint64 presentation);
    bool manualCatalogChanged(quint64 revision, quint64 currentRevision);
    bool batchChanged(quint64 revision, const QSet<QString> &updates,
                      quint64 currentRevision, const QSet<QString> &currentUpdates) const;

    bool duplicateApproved(const QString &id) const { return m_duplicateApproved == id; }
    void approveDuplicate(const QString &id) { m_duplicateApproved = id; }
    void clearDuplicate() { m_duplicateApproved.clear(); }
    void clearDuplicateIf(const QString &id);
    bool consumeDuplicate(const QString &id);
    bool lowSpaceApproved(const QString &id) const { return m_lowSpaceApproved == id; }
    void approveLowSpace(const QString &id) { m_lowSpaceApproved = id; }
    void clearLowSpace() { m_lowSpaceApproved.clear(); }
    bool lowSpaceBatchApproved() const { return m_lowSpaceBatchApproved; }
    void approveLowSpaceBatch(bool approved) { m_lowSpaceBatchApproved = approved; }

private:
    quint64 nextPresentation();
    quint64 m_nextPresentation = 0;
    quint64 m_meteredPresentation = 0;
    quint64 m_lowSpacePresentation = 0;
    quint64 m_duplicatePresentation = 0;
    Metered m_metered;
    LowSpace m_lowSpace;
    Duplicate m_duplicate;
    bool m_meteredConfirmed = false;
    QString m_duplicateApproved;
    QString m_lowSpaceApproved;
    bool m_lowSpaceBatchApproved = false;
};
