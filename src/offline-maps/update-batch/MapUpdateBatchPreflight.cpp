#include "MapUpdateBatchPreflight.h"

#include <algorithm>

MapUpdateBatchPreflight::Snapshot MapUpdateBatchPreflight::select(
    const QList<MapCatalog::Entry> &catalog, const QSet<QString> &updates, quint64 revision)
{
    Snapshot snapshot;
    snapshot.revision = revision;
    snapshot.updates = updates;
    for (const auto &entry : catalog) {
        if (updates.contains(entry.fileName))
            snapshot.queue.append(entry);
    }
    return snapshot;
}

bool MapUpdateBatchPreflight::Snapshot::changed(quint64 currentRevision, const QSet<QString> &currentUpdates) const
{
    return revision != currentRevision || updates != currentUpdates;
}

MapUpdateBatchPreflight::Snapshot MapUpdateBatchPreflight::Snapshot::awaitingConsent(Consent consent) const
{
    auto pending = *this;
    pending.m_awaitingConsent = true;
    pending.m_consent = consent;
    return pending;
}

MapUpdateBatchPreflight::Snapshot::ResumeDecision MapUpdateBatchPreflight::Snapshot::resumeConsent(
    Consent consent, bool accepted, quint64 currentRevision, const QSet<QString> &currentUpdates) const
{
    if (!m_awaitingConsent || m_consent != consent || !accepted)
        return ResumeDecision::Cancel;
    return changed(currentRevision, currentUpdates) ? ResumeDecision::Changed : ResumeDecision::Resume;
}

MapUpdateBatchPreflight::Snapshot::SpaceDecision MapUpdateBatchPreflight::Snapshot::decideSpace(
    long double peak, qint64 available, bool approved) const
{
    if (available >= 0 && peak > available)
        return SpaceDecision::Reject;
    constexpr qint64 reserve = 10 * 1024 * 1024;
    if (available >= 0 && peak > 0 && static_cast<long double>(available) - peak < reserve && !approved)
        return SpaceDecision::Confirm;
    return SpaceDecision::Proceed;
}

long double MapUpdateBatchPreflight::peakSpace(const Snapshot &snapshot, const QList<qint64> &existingSizes)
{
    long double growth = 0;
    long double peak = 0;
    for (qsizetype index = 0; index < snapshot.queue.size(); ++index) {
        const auto &entry = snapshot.queue.at(index);
        const auto compressed = std::max<qint64>(0, entry.downloadSize);
        const auto expanded = std::max<qint64>(0, entry.installedSize);
        peak = std::max(peak, growth + static_cast<long double>(compressed) + expanded);
        if (entry.installedSize > 0) {
            const auto existing = std::max<qint64>(0, existingSizes.value(index, 0));
            growth = std::max<long double>(0, growth + static_cast<long double>(expanded) - existing);
        }
    }
    return peak;
}
