#pragma once

#include <QTemporaryDir>

class QString;

class MapCoreSession
{
public:
    MapCoreSession(const QString &resourcesBundle, const QString &storageDirectory);
    ~MapCoreSession();

    MapCoreSession(const MapCoreSession &) = delete;
    MapCoreSession &operator=(const MapCoreSession &) = delete;

    bool isInitialized() const { return m_initialized; }

private:
    QTemporaryDir m_activeFonts;
    bool m_initialized = false;
};
