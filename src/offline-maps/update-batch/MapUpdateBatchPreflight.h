#pragma once

#include "../MapCatalog.h"

#include <QList>
#include <QSet>

namespace MapUpdateBatchPreflight {

struct Snapshot {
    QList<MapCatalog::Entry> queue;
    quint64 revision = 0;
    QSet<QString> updates;

    bool changed(quint64 currentRevision, const QSet<QString> &currentUpdates) const;
    enum class Consent { Metered, LowSpace };
    enum class ResumeDecision { Cancel, Changed, Resume };
    Snapshot awaitingConsent(Consent consent) const;
    ResumeDecision resumeConsent(Consent consent, bool accepted, quint64 currentRevision,
                                 const QSet<QString> &currentUpdates) const;
    enum class SpaceDecision { Proceed, Reject, Confirm };
    SpaceDecision decideSpace(long double peak, qint64 available, bool approved) const;

private:
    bool m_awaitingConsent = false;
    Consent m_consent = Consent::Metered;
};

Snapshot select(const QList<MapCatalog::Entry> &catalog, const QSet<QString> &updates, quint64 revision = 0);
long double peakSpace(const Snapshot &snapshot, const QList<qint64> &existingSizes);

}
