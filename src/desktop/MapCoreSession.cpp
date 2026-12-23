#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>

#include "MapCoreSession.h"

#include "../map/MapView.h"

#include <QDir>
#include <QFile>

MapCoreSession::MapCoreSession(const QString &resourcesBundle, const QString &storageDirectory)
{
    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        resourcesBundle);
    MapView::configureTerrainProjections();
    // The core scans recursively. Give it only active fonts, not the backup
    // directory or unrelated files below the map storage root.
    if (!m_activeFonts.isValid())
        return;
    const QDir mapsDirectory(QDir(storageDirectory).filePath(QStringLiteral("maps")));
    const auto fonts = mapsDirectory.entryInfoList({QStringLiteral("*.otf")},
                                                   QDir::Files | QDir::NoSymLinks);
    for (const auto &font : fonts) {
        if (!QFile::copy(font.absoluteFilePath(), QDir(m_activeFonts.path()).filePath(font.fileName())))
            return;
    }
    const auto fontDirectory = QFile::encodeName(m_activeFonts.path());
    m_initialized = OsmAnd::InitializeCore(resources, fontDirectory.constData());
}

MapCoreSession::~MapCoreSession()
{
    if (m_initialized)
        OsmAnd::ReleaseCore();
}
