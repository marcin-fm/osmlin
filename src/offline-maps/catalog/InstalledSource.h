#pragma once

#include "../MapCatalog.h"

#include <functional>

class QSettings;

// Persists installed resource identity and protects a voice's existing owner.
class InstalledSource
{
public:
    explicit InstalledSource(QString directory);
    void setSettings(QSettings *settings) { m_settings = settings; }
    void remember(const MapCatalog::Entry &entry);
    void rememberExisting(const QList<MapCatalog::Entry> &entries,
                          const std::function<QString(const MapCatalog::Entry &)> &localPath);
    void restore(MapCatalog::Entry &entry) const;
    bool acceptsVoice(const MapCatalog::Entry &entry) const;

private:
    static QString key(const QString &fileName);
    QString m_directory;
    QSettings *m_settings = nullptr;
};
