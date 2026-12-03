#pragma once

#include <QFileInfo>
#include <QUrl>

// Desktop launchers pass local files as file: URLs, while shell users may
// supply ordinary paths. Never reinterpret a remote URL as a local filename.
inline QUrl launchLocalFile(const QString &argument)
{
    const QUrl url(argument);
    if (!url.scheme().isEmpty()) {
        if (!url.isValid() || !url.isLocalFile()
            || (!url.host().isEmpty() && url.host() != QLatin1String("localhost")))
            return {};
        return QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absoluteFilePath());
    }
    return QUrl::fromLocalFile(QFileInfo(argument).absoluteFilePath());
}
