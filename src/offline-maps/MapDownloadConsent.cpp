#include "MapDownloads.h"

#include "NetworkConnection.h"

#include <QDir>
#include <QFileInfo>
#include <utility>

bool MapDownloads::rejectChangedBatch(quint64 revision, const QSet<QString> &updates)
{
    if (revision == m_catalogRevision && updates == m_updates)
        return false;
    m_error = tr("The available updates changed. Review them and try Update all again.");
    emit stateChanged();
    return true;
}

bool MapDownloads::rejectChangedManualCatalog(quint64 revision)
{
    if (!revision || revision == m_catalogRevision)
        return false;
    m_duplicateApprovedId.clear();
    m_error = tr("The catalog changed. Select the map again.");
    emit stateChanged();
    return true;
}

quint64 MapDownloads::nextConsentPresentation()
{
    ++m_nextConsentPresentation;
    if (!m_nextConsentPresentation)
        ++m_nextConsentPresentation;
    return m_nextConsentPresentation;
}

bool MapDownloads::deferMeteredDownload(std::function<void()> resume, quint64 catalogRevision, bool *promptIssued)
{
    if (m_pendingMeteredDownload)
        return true;
    if (m_meteredDownloadConfirmed)
        return false;
    const bool metered = m_meteredConnection ? m_meteredConnection()
        : (!m_endpoint.isLocalFile() && m_endpoint.host() != QLatin1String("127.0.0.1")
           && NetworkConnection::meteredOrCellular());
    if (rejectChangedManualCatalog(catalogRevision))
        return true;
    if (!metered)
        return false;
    m_pendingMeteredDownload = std::move(resume);
    m_pendingMeteredRevision = catalogRevision;
    m_pendingMeteredPresentation = nextConsentPresentation();
    if (promptIssued)
        *promptIssued = true;
    emit meteredDownloadConfirmationRequested(m_pendingMeteredPresentation);
    return true;
}

void MapDownloads::confirmMeteredDownload(quint64 presentation, bool accepted)
{
    if (!presentation || presentation != m_pendingMeteredPresentation)
        return;
    auto resume = std::exchange(m_pendingMeteredDownload, {});
    const auto revision = std::exchange(m_pendingMeteredRevision, 0);
    m_pendingMeteredPresentation = 0;
    if (accepted && resume && !rejectChangedManualCatalog(revision)) {
        m_meteredDownloadConfirmed = true;
        resume();
    } else if (resume) {
        m_duplicateApprovedId.clear();
    }
    if (resume && m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}

bool MapDownloads::downloadConfirmationPending() const
{
    return !m_pendingLowSpaceDownload.isEmpty() || m_pendingLowSpaceBatch || !m_duplicatePendingId.isEmpty();
}

void MapDownloads::confirmLowSpaceDownload(quint64 presentation, bool accepted)
{
    if (!presentation || presentation != m_pendingLowSpacePresentation)
        return;
    const auto id = std::exchange(m_pendingLowSpaceDownload, {});
    const auto revision = std::exchange(m_pendingLowSpaceRevision, 0);
    m_pendingLowSpacePresentation = 0;
    const bool batch = std::exchange(m_pendingLowSpaceBatch, false);
    const auto batchRevision = std::exchange(m_pendingBatchCatalogRevision, 0);
    const auto batchUpdates = std::exchange(m_pendingBatchUpdates, {});
    if (accepted && !id.isEmpty() && !rejectChangedManualCatalog(revision)) {
        m_approvedLowSpaceDownload = id;
        download(id);
        m_approvedLowSpaceDownload.clear();
    } else if (accepted && batch && !rejectChangedBatch(batchRevision, batchUpdates)) {
        m_approvedLowSpaceBatch = true;
        updateAll();
        m_approvedLowSpaceBatch = false;
    } else if (!id.isEmpty()) {
        m_duplicateApprovedId.clear();
    }
    if ((!id.isEmpty() || batch) && m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}

bool MapDownloads::hasDuplicateMap(const MapCatalog::Entry &entry) const
{
    if (entry.incremental || !entry.sourceUrl.isEmpty()
        || (entry.type != MapCatalog::Type::Standard && entry.type != MapCatalog::Type::Roads)
        || QFileInfo::exists(localPath(entry)))
        return false;
    const auto region = MapCatalog::liveRegion(entry.fileName);
    if (region.isEmpty())
        return false;
    const auto suffix = entry.type == MapCatalog::Type::Standard ? QStringLiteral(".road.obf")
                                                                : QStringLiteral(".obf");
    return QFileInfo(QDir(m_directory).filePath(region + suffix)).isFile();
}

void MapDownloads::confirmDuplicateMap(quint64 presentation, bool accepted)
{
    if (!presentation || presentation != m_duplicatePendingPresentation)
        return;
    const auto id = std::exchange(m_duplicatePendingId, {});
    const auto revision = std::exchange(m_duplicatePendingRevision, 0);
    m_duplicatePendingPresentation = 0;
    if (id.isEmpty())
        return;
    if (accepted && revision != m_catalogRevision) {
        m_duplicateApprovedId.clear();
        m_error = tr("The catalog changed. Select the map again.");
        emit stateChanged();
        if (m_liveOneShot && m_activity.isEmpty())
            m_liveTimer.start(0);
        return;
    }
    if (accepted && m_activity.isEmpty() && !downloadConfirmationPending() && !m_pendingMeteredDownload) {
        m_duplicateApprovedId = id;
        download(id);
    }
    if (m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}
