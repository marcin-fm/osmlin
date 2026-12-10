#include "OsmBulkUpload.h"

#include "OsmAccount.h"
#include "OsmNotes.h"
#include "OsmPoiEdits.h"

#include <QSet>
#include <QTimer>

OsmBulkUpload::OsmBulkUpload(OsmNotes &notes, OsmPoiEdits &pois)
    : m_notes(notes), m_pois(pois)
{
    connect(&notes, &OsmNotes::publicationFinished, this,
            [this](const QString &id, bool confirmed, bool removed, const QString &error) {
        if (m_waiting && m_current.value(QStringLiteral("kind")).toString() == u"note"
            && m_current.value(QStringLiteral("id")).toString() == id)
            finishItem(confirmed, removed, error);
    });
    connect(&pois, &OsmPoiEdits::publicationFinished, this,
            [this](const QString &id, bool confirmed, bool removed, const QString &error) {
        if (m_waiting && m_current.value(QStringLiteral("kind")).toString() == u"poi"
            && m_current.value(QStringLiteral("id")).toString() == id)
            finishItem(confirmed, removed, error);
    });
    if (notes.account())
        connect(notes.account(), &OsmAccount::changed, this, &OsmBulkUpload::cancel);
    if (pois.account() && pois.account() != notes.account())
        connect(pois.account(), &OsmAccount::changed, this, &OsmBulkUpload::cancel);
}

bool OsmBulkUpload::start(const QVariantList &selection, const QString &comment)
{
    if (m_running || selection.isEmpty() || !m_notes.publishingDraftId().isEmpty()
        || !m_pois.publishingId().isEmpty())
        return false;
    QSet<QString> seen;
    bool containsPoi = false;
    QVariantList pending;
    for (const auto &value : selection) {
        const auto item = value.toMap();
        const auto kind = item.value(QStringLiteral("kind")).toString();
        const auto id = item.value(QStringLiteral("id")).toString();
        if ((kind != u"note" && kind != u"poi") || id.isEmpty()
            || seen.contains(kind + u':' + id))
            return false;
        seen.insert(kind + u':' + id);
        containsPoi |= kind == u"poi";
        const auto draft = kind == u"note" ? m_notes.draft(id) : m_pois.draft(id);
        const auto snapshot = item.contains(QStringLiteral("snapshot"))
            ? item.value(QStringLiteral("snapshot")).toMap() : draft;
        pending.append(QVariantMap{{QStringLiteral("kind"), kind}, {QStringLiteral("id"), id},
                                   {QStringLiteral("snapshot"), snapshot}});
    }
    if (containsPoi && (comment.trimmed().isEmpty() || !m_pois.account()
                        || !m_pois.account()->signedIn()))
        return false;
    m_pending = pending;
    m_results.clear();
    m_comment = comment;
    m_running = true;
    m_cancelled = false;
    emit changed();
    QTimer::singleShot(0, this, &OsmBulkUpload::next);
    return true;
}

void OsmBulkUpload::cancel()
{
    if (!m_running)
        return;
    m_cancelled = true;
    if (!m_waiting)
        QTimer::singleShot(0, this, &OsmBulkUpload::next);
}

void OsmBulkUpload::next()
{
    if (!m_running || m_waiting)
        return;
    if (m_cancelled || m_pending.isEmpty()) {
        m_pending.clear();
        m_running = false;
        emit changed();
        return;
    }
    m_current = m_pending.takeFirst().toMap();
    const auto kind = m_current.value(QStringLiteral("kind")).toString();
    const auto id = m_current.value(QStringLiteral("id")).toString();
    if (!m_notes.publishingDraftId().isEmpty() || !m_pois.publishingId().isEmpty()) {
        finishItem(false, false, tr("Another OpenStreetMap publication is in progress."));
        return;
    }
    const auto draft = kind == u"note" ? m_notes.draft(id) : m_pois.draft(id);
    const auto snapshot = m_current.take(QStringLiteral("snapshot")).toMap();
    if (draft != snapshot) {
        finishItem(false, false, tr("Draft changed after selection. Review it before publishing."));
        return;
    }
    if (draft.isEmpty()) {
        finishItem(false, false, tr("Draft no longer exists."));
        return;
    }
    if (draft.value(QStringLiteral("publicationUncertain")).toBool()) {
        finishItem(false, false, tr("Check the previous publication before retrying this draft."));
        return;
    }
    m_waiting = true;
    bool started = false;
    if (kind == u"poi") {
        started = m_pois.publishIfUnchanged(id, m_comment, snapshot);
    } else {
        started = m_notes.publishIfUnchanged(id, snapshot, m_notes.account() && m_notes.account()->signedIn());
    }
    if (!started) {
        const auto error = kind == u"poi" ? m_pois.error() : m_notes.publicationError();
        finishItem(false, false, error.isEmpty() ? tr("This draft could not be published.") : error);
    }
}

void OsmBulkUpload::finishItem(bool confirmed, bool removed, const QString &error)
{
    m_waiting = false;
    auto result = m_current;
    result.insert(QStringLiteral("remoteConfirmed"), confirmed);
    result.insert(QStringLiteral("localRemoved"), removed);
    result.insert(QStringLiteral("error"), error);
    m_results.append(result);
    m_current.clear();
    emit changed();
    QTimer::singleShot(0, this, &OsmBulkUpload::next);
}
