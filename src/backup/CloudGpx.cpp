#include "CloudGpx.h"

#include "PlaceBackup.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <limits>
#define ZLIB_CONST
#include <zlib.h>

namespace {
bool unpack(const QByteArray &gzip, QIODevice &output, qsizetype limit)
{
    if (gzip.isEmpty() || gzip.size() > limit || !output.open(QIODevice::WriteOnly))
        return false;
    z_stream stream{};
    stream.next_in = reinterpret_cast<const Bytef *>(gzip.constData());
    stream.avail_in = static_cast<uInt>(gzip.size());
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return false;

    std::array<char, 64 * 1024> buffer;
    int status;
    qsizetype total = 0;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        status = inflate(&stream, Z_NO_FLUSH);
        const auto count = static_cast<qsizetype>(buffer.size() - stream.avail_out);
        if (count > limit - total || output.write(buffer.data(), count) != count) {
            inflateEnd(&stream);
            return false;
        }
        total += count;
        if (status == Z_STREAM_END && stream.avail_in > 0) {
            // Each member has its own checksum, but all share the caller's size limit.
            status = inflateReset(&stream);
        }
    } while (status == Z_OK);

    const bool complete = status == Z_STREAM_END && stream.avail_in == 0 && total > 0;
    inflateEnd(&stream);
    return complete;
}
}

bool CloudGpx::validPath(const QString &name)
{
    const auto parts = name.split(u'/');
    if (parts.size() > 32 || name.size() > 4096 || !name.endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive))
        return false;
    return std::all_of(parts.cbegin(), parts.cend(), [](const QString &part) {
        return !part.isEmpty() && part.toUtf8().size() <= 255 && part != u"." && part != u".." && !part.contains(u'\\')
            && !part.contains(u':') && std::none_of(part.cbegin(), part.cend(), [](QChar character) {
                   return character.category() == QChar::Other_Control;
               });
    });
}

QByteArray CloudGpx::encodeGzip(const QByteArray &plain)
{
    if (plain.isEmpty() || plain.size() > downloadLimit)
        return {};
    z_stream stream{};
    stream.next_in = reinterpret_cast<const Bytef *>(plain.constData());
    stream.avail_in = static_cast<uInt>(plain.size());
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    QByteArray gzip;
    std::array<char, 64 * 1024> buffer;
    int status;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        status = deflate(&stream, Z_FINISH);
        gzip.append(buffer.data(), buffer.size() - stream.avail_out);
    } while (status == Z_OK && gzip.size() <= downloadLimit);
    deflateEnd(&stream);
    return status == Z_STREAM_END && gzip.size() <= downloadLimit ? gzip : QByteArray{};
}

QByteArray CloudGpx::decodeGzip(const QByteArray &gzip, qsizetype limit)
{
    QBuffer output;
    return unpack(gzip, output, limit) ? output.data() : QByteArray{};
}

std::optional<CloudGpx::Appearance> CloudGpx::decodeAppearance(const QString &name, const QByteArray &gzip)
{
    QBuffer json;
    if (!unpack(gzip, json, appearanceLimit))
        return std::nullopt;
    const auto item = QJsonDocument::fromJson(json.data()).object();
    auto file = item.value(QStringLiteral("file")).toString();
    if (file.startsWith(u'/'))
        file.remove(0, 1);
    // Android settings items can carry either an application-relative or a GPX-relative path.
    if (item.value(QStringLiteral("type")).toString() != u"GPX"
        || (file != name && file != QStringLiteral("tracks/") + name))
        return std::nullopt;
    Appearance appearance{item.value(QStringLiteral("color")).toString(),
                          item.value(QStringLiteral("width")).toVariant().toString(), std::nullopt};
    const auto splitType = item.value(QStringLiteral("split_type"));
    if (!splitType.isUndefined() || item.contains(QStringLiteral("split_interval"))) {
        const auto interval = item.value(QStringLiteral("split_interval"));
        bool converted = false;
        const auto secondsOrMeters = interval.isDouble() ? interval.toDouble() : interval.toString().toDouble(&converted);
        appearance.split = Appearance::Split{splitType.toString(),
            interval.isDouble() || converted ? secondsOrMeters : std::numeric_limits<double>::quiet_NaN()};
    }
    return appearance;
}

QString CloudGpx::restore(const QString &type, const QString &name, const QByteArray &gzip,
                          const Appearance &appearance, PlaceBackup &backup, bool &appearanceSaved,
                          qint64 sourceTime, bool &timeSaved)
{
    if ((type != u"GPX" && type != u"FAVOURITES") || !validPath(name))
        return QCoreApplication::translate("CloudBackup", "The cloud GPX file has an invalid name or type.");
    const QTemporaryDir directory;
    if (!directory.isValid())
        return QCoreApplication::translate("CloudBackup", "Could not create a temporary folder for this download.");
    const auto path = directory.filePath(name.section(u'/', -1));
    QFile file(path);
    if (!unpack(gzip, file, downloadLimit) || !file.flush())
        return QCoreApplication::translate("CloudBackup", "The cloud download is not a complete gzip GPX file.");
    file.close();

    const auto separator = name.lastIndexOf(u'/');
    const auto folder = separator < 0 ? QString() : name.left(separator);
    QPointer<PlaceBackup> guarded(&backup);
    const bool imported = backup.importCloudGpx(path, type == u"FAVOURITES", folder,
                                                appearance, appearanceSaved, sourceTime, timeSaved);
    if (!guarded)
        return QCoreApplication::translate("CloudBackup", "Local backup storage is no longer available.");
    return imported ? QString() : guarded->error();
}
