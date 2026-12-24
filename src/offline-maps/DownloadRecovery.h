#pragma once

#include "MapCatalog.h"

#include <QStringList>
#include <QVariantMap>

class QSettings;

// Owns the persisted recovery identities and the currently recorded attempt.
// The caller publishes errors and starts transfers only after begin succeeds.
class DownloadRecovery
{
public:
    enum class BeginResult { Started, SourceUnavailable, SaveFailed };
    enum class DiscardResult { Ignored, Saved, SaveFailed };

    void setSettings(QSettings *settings) { m_settings = settings; }
    QString first() const;
    bool validate(const MapCatalog::Entry &entry, const QList<MapCatalog::Entry> &entries,
                  const QUrl &endpoint) const;
    BeginResult begin(const MapCatalog::Entry &entry, const QList<MapCatalog::Entry> &entries,
                      const QUrl &endpoint);
    bool finish(bool cancelled, bool hasError);
    DiscardResult discard();

private:
    QStringList downloads() const;
    bool save(const QStringList &ids, const QVariantMap &owners);

    QSettings *m_settings = nullptr;
    bool m_active = false;
    QString m_activeId;
};
