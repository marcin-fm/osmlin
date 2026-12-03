#pragma once

#include <archive.h>
#include <archive_entry.h>

#include <QJsonObject>

#include <memory>

class QIODevice;

namespace OsfArchive {
inline constexpr int manifestVersion = 3;
inline constexpr qsizetype maxManifestBytes = 4 * 1024 * 1024;
inline constexpr qsizetype maxEntries = 8192;
inline const auto manifestName = QStringLiteral("items.json");

using Reader = std::unique_ptr<archive, decltype(&archive_read_free)>;
using Writer = std::unique_ptr<archive, decltype(&archive_write_free)>;

QString entryPath(QString name);
QString zipEntryPath(archive_entry *entry);
bool regularFile(archive_entry *entry);
Reader openZip(const QString &path);
bool extract(archive *reader, QIODevice &output, qint64 limit);
QJsonObject readManifest(const QString &path);
Writer openZipWriter(QIODevice &output);
bool writeEntry(archive *writer, const QString &path, QIODevice &input);
}
