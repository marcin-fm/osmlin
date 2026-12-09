#include "OsfArchive.h"

#include <QBuffer>
#include <QFile>
#include <QJsonDocument>
#include <algorithm>

namespace {
bool hasZipEnd(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() < 22
        || !file.seek(qMax<qint64>(0, file.size() - 131072)))
        return false;
    const auto tail = file.readAll();
    for (qsizetype i = tail.size() - 22; i >= 0; --i) {
        if (tail.mid(i, 4) != QByteArrayLiteral("PK\x05\x06"))
            continue;
        const auto comment = quint8(tail.at(i + 20)) | (quint16(quint8(tail.at(i + 21))) << 8);
        const auto end = i + 22 + comment;
        if (end <= tail.size()
            && std::all_of(tail.cbegin() + end, tail.cend(), [](char c) { return c == 0; }))
            return true;
    }
    return false;
}
}

QString OsfArchive::entryPath(QString name)
{
    if (name.startsWith(u'/'))
        name.remove(0, 1);
    const auto parts = name.split(u'/');
    for (const auto &part : parts) {
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..")
            || part.contains(u'\\') || part.contains(u'\0'))
            return {};
    }
    return name;
}

QString OsfArchive::zipEntryPath(archive_entry *entry)
{
    const char *path = archive_entry_pathname_utf8(entry);
    auto name = QString::fromUtf8(path ? path : archive_entry_pathname(entry));
    const auto separator = name.indexOf(u'/');
    if (separator > 0 && name.left(separator).endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive))
        name.remove(0, separator + 1);
    return entryPath(name);
}

bool OsfArchive::regularFile(archive_entry *entry)
{
    return archive_entry_filetype(entry) == AE_IFREG && !archive_entry_hardlink(entry);
}

OsfArchive::Reader OsfArchive::openZip(const QString &path)
{
    Reader reader(archive_read_new(), &archive_read_free);
    if (!reader || !hasZipEnd(path) || archive_read_support_format_zip(reader.get()) != ARCHIVE_OK
        || archive_read_open_filename(reader.get(), QFile::encodeName(path).constData(), 64 * 1024) != ARCHIVE_OK)
        reader.reset();
    return reader;
}

bool OsfArchive::extract(archive *reader, QIODevice &output, qint64 limit)
{
    char buffer[64 * 1024];
    la_ssize_t size;
    while ((size = archive_read_data(reader, buffer, sizeof(buffer))) > 0) {
        if (size > limit || output.write(buffer, size) != size)
            return false;
        limit -= size;
    }
    return size == 0;
}

QJsonObject OsfArchive::readManifest(const QString &path)
{
    auto reader = openZip(path);
    if (!reader)
        return {};
    archive_entry *header = nullptr;
    qsizetype count = 0;
    QJsonObject manifest;
    bool found = false;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > maxEntries)
            return {};
        if (zipEntryPath(header) != manifestName)
            continue;
        if (found)
            return {};
        found = true;
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        if (!regularFile(header) || !extract(reader.get(), buffer, maxManifestBytes))
            return {};
        manifest = QJsonDocument::fromJson(data).object();
    }
    return status == ARCHIVE_EOF && found ? manifest : QJsonObject{};
}

namespace {
la_ssize_t writeZip(archive *, void *destination, const void *data, size_t size)
{
    auto *output = static_cast<QIODevice *>(destination);
    const auto written = output->write(static_cast<const char *>(data), size);
    return written == static_cast<qint64>(size) ? written : -1;
}
}

OsfArchive::Writer OsfArchive::openZipWriter(QIODevice &output)
{
    Writer writer(archive_write_new(), &archive_write_free);
    if (!writer || archive_write_set_format_zip(writer.get()) != ARCHIVE_OK
        || archive_write_open(writer.get(), &output, nullptr, writeZip, nullptr) != ARCHIVE_OK)
        writer.reset();
    return writer;
}

bool OsfArchive::writeEntry(archive *writer, const QString &path, QIODevice &input)
{
    if (input.isSequential() || input.pos() != 0)
        return false;
    const auto expectedSize = input.size();
    if (expectedSize < 0)
        return false;
    const std::unique_ptr<archive_entry, decltype(&archive_entry_free)> header(archive_entry_new(),
                                                                             &archive_entry_free);
    if (!header)
        return false;
    archive_entry_set_pathname_utf8(header.get(), path.toUtf8().constData());
    archive_entry_set_size(header.get(), expectedSize);
    archive_entry_set_filetype(header.get(), AE_IFREG);
    archive_entry_set_perm(header.get(), 0600);
    if (archive_write_header(writer, header.get()) != ARCHIVE_OK)
        return false;
    char buffer[64 * 1024];
    qint64 size;
    qint64 remaining = expectedSize;
    while ((size = input.read(buffer, sizeof(buffer))) > 0) {
        if (size > remaining || archive_write_data(writer, buffer, size) != size)
            return false;
        remaining -= size;
    }
    return size == 0 && remaining == 0 && archive_write_finish_entry(writer) == ARCHIVE_OK;
}
