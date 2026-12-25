#include "MapDownloads.h"

#include "NetworkConnection.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <utility>

bool MapDownloads::rejectChangedBatch(const MapUpdateBatchPreflight::Snapshot &batch)
{
    if (!batch.changed(m_downloadCatalog.revision(), m_installedInventory.updates()))
        return false;
    m_error = tr("The available updates changed. Review them and try Update all again.");
    emit stateChanged();
    return true;
}

bool MapDownloads::rejectChangedManualCatalog(quint64 revision)
{
    if (!m_consent.manualCatalogChanged(revision, m_downloadCatalog.revision()))
        return false;
    m_error = tr("The catalog changed. Select the map again.");
    emit stateChanged();
    return true;
}

bool MapDownloads::deferMeteredDownload(std::function<void()> resume, quint64 catalogRevision, bool *promptIssued)
{
    if (m_consent.meteredPending())
        return true;
    if (m_consent.meteredConfirmed())
        return false;
    const bool metered = m_meteredConnection ? m_meteredConnection()
        : (!m_endpoint.isLocalFile() && m_endpoint.host() != QLatin1String("127.0.0.1")
           && NetworkConnection::meteredOrCellular());
    if (rejectChangedManualCatalog(catalogRevision))
        return true;
    if (!metered)
        return false;
    const auto presentation = m_consent.requestMetered(std::move(resume), catalogRevision);
    if (promptIssued)
        *promptIssued = true;
    emit meteredDownloadConfirmationRequested(presentation);
    return true;
}

void MapDownloads::confirmMeteredDownload(quint64 presentation, bool accepted)
{
    QPointer<MapDownloads> guard(this);
    auto [resume, revision] = m_consent.takeMetered(presentation);
    const bool changed = accepted && resume && rejectChangedManualCatalog(revision);
    if (!guard)
        return;
    if (accepted && resume && !changed) {
        m_consent.confirmMetered();
        resume();
        if (!guard)
            return;
    } else if (resume) {
        m_consent.clearDuplicate();
    }
    if (resume && m_liveController.oneShot() && m_activity.isEmpty())
        m_liveController.wake();
}

bool MapDownloads::downloadConfirmationPending() const
{
    return m_consent.confirmationPending();
}

void MapDownloads::confirmLowSpaceDownload(quint64 presentation, bool accepted)
{
    QPointer<MapDownloads> guard(this);
    const auto [id, revision, batch, batchSnapshot] = m_consent.takeLowSpace(presentation);
    const bool manualChanged = accepted && !id.isEmpty() && rejectChangedManualCatalog(revision);
    if (!guard)
        return;
    using Snapshot = MapUpdateBatchPreflight::Snapshot;
    const auto batchDecision = id.isEmpty() && batch
        ? batchSnapshot.resumeConsent(Snapshot::Consent::LowSpace, accepted,
                                      m_downloadCatalog.revision(), m_installedInventory.updates())
        : Snapshot::ResumeDecision::Cancel;
    if (batchDecision == Snapshot::ResumeDecision::Changed) {
        m_error = tr("The available updates changed. Review them and try Update all again.");
        emit stateChanged();
    }
    if (!guard)
        return;
    if (accepted && !id.isEmpty() && !manualChanged) {
        m_consent.approveLowSpace(id);
        download(id);
        if (!guard)
            return;
        m_consent.clearLowSpace();
    } else if (batch && batchDecision == Snapshot::ResumeDecision::Resume) {
        m_consent.approveLowSpaceBatch(true);
        updateAll();
        if (!guard)
            return;
        m_consent.approveLowSpaceBatch(false);
    } else if (!id.isEmpty()) {
        m_consent.clearDuplicate();
    }
    if ((!id.isEmpty() || batch) && m_liveController.oneShot() && m_activity.isEmpty())
        m_liveController.wake();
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
    QPointer<MapDownloads> guard(this);
    const auto [id, revision] = m_consent.takeDuplicate(presentation);
    if (id.isEmpty())
        return;
    if (accepted && revision != m_downloadCatalog.revision()) {
        m_consent.clearDuplicate();
        m_error = tr("The catalog changed. Select the map again.");
        emit stateChanged();
        if (!guard)
            return;
        if (m_liveController.oneShot() && m_activity.isEmpty())
            m_liveController.wake();
        return;
    }
    if (accepted && m_activity.isEmpty() && !downloadConfirmationPending() && !m_consent.meteredPending()) {
        m_consent.approveDuplicate(id);
        download(id);
        if (!guard)
            return;
    }
    if (m_liveController.oneShot() && m_activity.isEmpty())
        m_liveController.wake();
}
