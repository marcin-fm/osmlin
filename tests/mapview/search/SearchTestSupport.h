#pragma once

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <zlib.h>

inline QUrl searchMap(const QString &fixture, const QTemporaryDir &directory)
{
    QFile destination(directory.filePath(fixture + QStringLiteral(".obf")));
    if (!destination.open(QIODevice::WriteOnly))
        return {};
    const auto source = QFile::encodeName(QDir(QStringLiteral(OSMLIN_SEARCH_FIXTURES))
        .filePath(fixture + QStringLiteral(".obf.gz")));
    auto gzip = gzopen(source.constData(), "rb");
    if (!gzip)
        return {};
    char buffer[8192];
    bool ok = true;
    int bytes = 0;
    while ((bytes = gzread(gzip, buffer, sizeof(buffer))) > 0) {
        ok = destination.write(buffer, bytes) == bytes;
        if (!ok)
            break;
    }
    const int closeResult = gzclose(gzip);
    if (!ok || bytes < 0 || closeResult != Z_OK || !destination.flush())
        return {};
    return QUrl::fromLocalFile(destination.fileName());
}
