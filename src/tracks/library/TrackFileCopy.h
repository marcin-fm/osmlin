#pragma once

#include <QFile>
#include <QSaveFile>

namespace TrackFileCopy {
inline bool publish(const QString &sourcePath, const QString &destinationPath)
{
    QFile source(sourcePath);
    QSaveFile destination(destinationPath);
    if (!source.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly))
        return false;
    while (!source.atEnd()) {
        const auto bytes = source.read(64 * 1024);
        if (bytes.isEmpty() || destination.write(bytes) != bytes.size())
            return false;
    }
    return destination.commit();
}
}
