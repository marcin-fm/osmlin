#include "DownloadConsentTransaction.h"

#include <utility>

bool DownloadConsentTransaction::confirmationPending() const
{
    return !m_lowSpace.id.isEmpty() || m_lowSpace.batch || !m_duplicate.id.isEmpty();
}

quint64 DownloadConsentTransaction::nextPresentation()
{
    if (!++m_nextPresentation)
        ++m_nextPresentation;
    return m_nextPresentation;
}

quint64 DownloadConsentTransaction::requestMetered(std::function<void()> resume, quint64 revision)
{
    m_metered = {std::move(resume), revision};
    return m_meteredPresentation = nextPresentation();
}

DownloadConsentTransaction::Metered DownloadConsentTransaction::takeMetered(quint64 presentation)
{
    if (!presentation || presentation != m_meteredPresentation)
        return {};
    m_meteredPresentation = 0;
    return std::exchange(m_metered, {});
}

quint64 DownloadConsentTransaction::requestLowSpace(const QString &id, quint64 revision)
{
    m_lowSpace.id = id;
    m_lowSpace.revision = revision;
    return m_lowSpacePresentation = nextPresentation();
}

quint64 DownloadConsentTransaction::requestLowSpaceBatch(quint64 revision, const QSet<QString> &updates)
{
    m_lowSpace.batch = true;
    m_lowSpace.batchRevision = revision;
    m_lowSpace.updates = updates;
    return m_lowSpacePresentation = nextPresentation();
}

DownloadConsentTransaction::LowSpace DownloadConsentTransaction::takeLowSpace(quint64 presentation)
{
    if (!presentation || presentation != m_lowSpacePresentation)
        return {};
    m_lowSpacePresentation = 0;
    return std::exchange(m_lowSpace, {});
}

quint64 DownloadConsentTransaction::requestDuplicate(const QString &id, quint64 revision)
{
    m_duplicate = {id, revision};
    return m_duplicatePresentation = nextPresentation();
}

DownloadConsentTransaction::Duplicate DownloadConsentTransaction::takeDuplicate(quint64 presentation)
{
    if (!presentation || presentation != m_duplicatePresentation)
        return {};
    m_duplicatePresentation = 0;
    return std::exchange(m_duplicate, {});
}

bool DownloadConsentTransaction::manualCatalogChanged(quint64 revision, quint64 currentRevision)
{
    if (!revision || revision == currentRevision)
        return false;
    clearDuplicate();
    return true;
}

bool DownloadConsentTransaction::batchChanged(quint64 revision, const QSet<QString> &updates,
                                               quint64 currentRevision, const QSet<QString> &currentUpdates) const
{
    return revision != currentRevision || updates != currentUpdates;
}

void DownloadConsentTransaction::clearDuplicateIf(const QString &id)
{
    if (m_duplicateApproved == id)
        m_duplicateApproved.clear();
}

bool DownloadConsentTransaction::consumeDuplicate(const QString &id)
{
    return std::exchange(m_duplicateApproved, {}) == id;
}
