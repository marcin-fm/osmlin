#pragma once

#include <QFileInfo>
#include <QDir>
#include <QSettings>
#include <QStringList>

// Inspection only: never create or modify a legacy settings file.
inline QString legacyStorageProblem(const QString &fileName)
{
    const QFileInfo file(fileName);
    auto parent = file.absoluteDir();
    for (;;) {
        const QFileInfo directory(parent.absolutePath());
        if (directory.isSymLink())
            return QStringLiteral("Legacy configuration has a symbolic link parent.");
        const auto previous = parent.absolutePath();
        if (!parent.cdUp() || parent.absolutePath() == previous)
            break;
    }
    if (file.isSymLink())
        return QStringLiteral("Legacy configuration is a symbolic link.");
    if (!file.exists())
        return {};
    if (!file.isFile() || !file.isReadable())
        return QStringLiteral("Legacy configuration cannot be read.");

    QSettings old(fileName, QSettings::IniFormat);
    old.setFallbacksEnabled(false);
    old.sync();
    if (old.status() != QSettings::NoError)
        return QStringLiteral("Legacy configuration cannot be parsed.");
    for (const auto &key : {QStringLiteral("storage/pendingParent"),
                            QStringLiteral("storage/pendingMedia"),
                            QStringLiteral("storage/pendingDevice")}) {
        if (old.contains(key))
            return QStringLiteral("Legacy storage migration requires review.");
    }
    for (const auto &name : {QStringLiteral("data"), QStringLiteral("media")}) {
        const auto path = QStringLiteral("storage/") + name;
        const auto device = path + QStringLiteral("Device");
        if (old.contains(path) != old.contains(device)
            || (old.contains(path)
                && (old.value(path).toString().isEmpty() || old.value(device).toByteArray().isEmpty())))
            return QStringLiteral("Legacy storage location has no complete device identity.");
    }
    return {};
}
