#pragma once

#include <QDir>
#include <QStandardPaths>
#include <QString>

// This schema version is independent of the application release version.
// Explicit filenames avoid QSettings' organization/system fallback chain.
inline QString appSettingsFile()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(QStringLiteral("osmlin/settings-v1.ini"));
}
