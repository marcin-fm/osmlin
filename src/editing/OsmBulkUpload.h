#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQmlIntegration>

class OsmNotes;
class OsmPoiEdits;

// Serializes explicitly selected local edits. Ambiguous previous uploads are never retried.
class OsmBulkUpload : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(bool running READ running NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed FINAL)

public:
    OsmBulkUpload(OsmNotes &notes, OsmPoiEdits &pois);
    bool running() const { return m_running; }
    QVariantList results() const { return m_results; }
    Q_INVOKABLE bool start(const QVariantList &selection, const QString &comment);
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    void next();
    void finishItem(bool confirmed, bool removed, const QString &error);

    OsmNotes &m_notes;
    OsmPoiEdits &m_pois;
    QVariantList m_pending;
    QVariantList m_results;
    QVariantMap m_current;
    QString m_comment;
    bool m_running = false;
    bool m_cancelled = false;
    bool m_waiting = false;
};
