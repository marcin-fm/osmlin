#include <OsmAndCore/QtExtensions.h>

#include "MapCatalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryFile>
#include <QTimeZone>
#include <QUrlQuery>
#include <QUuid>
#include <QXmlStreamReader>

#include <OsmAndCore/Data/ObfFile.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/ITypefaceFinder.h>
#include <OsmAndCore/SkiaUtilities.h>
#include <OsmAndCore/GpxDocument.h>

#include <archive.h>
#include <archive_entry.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <memory>
#include <system_error>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/fs.h>

namespace {
using Archive = std::unique_ptr<archive, decltype(&archive_read_free)>;

QString tr(const char *text)
{
    return QCoreApplication::translate("MapCatalog", text);
}

QString archiveError(archive *reader)
{
    return QString::fromUtf8(archive_error_string(reader));
}

std::shared_ptr<const OsmAnd::ObfInfo> mapInfo(const QFileInfo &file)
{
    if (!file.isFile() || !file.isReadable())
        return {};
    const auto obf = std::make_shared<OsmAnd::ObfFile>(file.absoluteFilePath());
    const auto info = OsmAnd::ObfReader(obf).obtainInfo();
    return info && info->version == 2 ? info : nullptr;
}

QString extractMap(archive *reader, QTemporaryFile &output, qint64 limit, bool exact,
                   const std::shared_ptr<MapCatalog::InstallControl> &control)
{
    if (!output.open())
        return output.errorString();
    char buffer[65536];
    qint64 written = 0;
    while (true) {
        if (control && control->isCancelled())
            return tr("Installation cancelled.");
        const auto count = archive_read_data(reader, buffer, sizeof(buffer));
        if (count < 0)
            return archiveError(reader);
        if (count == 0)
            break;
        if (count > limit - written)
            return exact ? tr("The map is larger than advertised.") : tr("The live update is too large.");
        if (output.write(buffer, count) != count)
            return output.errorString();
        written += count;
    }
    return written > 0 && (!exact || written == limit) ? QString() : tr("The map file is incomplete.");
}
}

bool MapCatalog::InstallControl::cancel()
{
    const std::lock_guard lock(mutex);
    if (committed)
        return false;
    cancelled = true;
    return true;
}

bool MapCatalog::InstallControl::isCancelled()
{
    const std::lock_guard lock(mutex);
    return cancelled;
}

bool MapCatalog::validElevationFile(const QString &path)
{
    static std::once_flag registered;
    std::call_once(registered, [] { GDALAllRegister(); });
    const char *drivers[] = {"GTiff", nullptr};
    using Dataset = std::unique_ptr<GDALDataset, decltype(&GDALClose)>;
    const Dataset data(static_cast<GDALDataset *>(GDALOpenEx(
        QFile::encodeName(path).constData(), GDAL_OF_RASTER, drivers, nullptr, nullptr)), GDALClose);
    if (!data || data->GetRasterCount() != 1 || data->GetRasterBand(1)->GetColorTable())
        return false;
    OGRSpatialReference source, mercator;
    const char *projection = data->GetProjectionRef();
    if (!projection || source.SetFromUserInput(projection) != OGRERR_NONE
        || mercator.importFromEPSG(3857) != OGRERR_NONE || !source.IsSame(&mercator))
        return false;
    double transform[6];
    return data->GetGeoTransform(transform) == CE_None
        && std::all_of(std::begin(transform), std::end(transform), [](double n) { return std::isfinite(n); })
        && transform[1] > 0 && transform[5] < 0 && transform[2] == 0 && transform[4] == 0;
}

bool MapCatalog::validMapFile(const QString &path)
{
    return bool(mapInfo(QFileInfo(path)));
}

qint64 MapCatalog::installedTimestamp(const QString &path)
{
    const QFileInfo file(path);
    const auto info = mapInfo(file);
    return info ? (info->creationTimestamp ? info->creationTimestamp : file.lastModified().toMSecsSinceEpoch()) : 0;
}

qint64 MapCatalog::liveTimestamp(const QString &path)
{
    const auto info = mapInfo(QFileInfo(path));
    return info && info->isLiveUpdate ? info->creationTimestamp : 0;
}

QString MapCatalog::installArchive(const QString &archivePath, const Entry &entry, const QString &directory,
                                   std::shared_ptr<InstallControl> control)
{
    if (entry.type == Type::Voice) {
        static const QRegularExpression safeName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_-]*_0\.voice\.zip\z)"));
        if (!safeName.match(entry.fileName).hasMatch() || entry.fileName != entry.archiveName)
            return tr("The voice package has an invalid name.");
        QTemporaryFile output(QDir(directory).filePath(QStringLiteral(".voice-XXXXXX")));
        if (!output.open())
            return output.errorString();
        QFile source(archivePath);
        if (!source.open(QIODevice::ReadOnly))
            return source.errorString();
        while (!source.atEnd()) {
            if (control && control->isCancelled())
                return tr("Installation cancelled.");
            const auto chunk = source.read(65536);
            if (chunk.isEmpty() || output.write(chunk) != chunk.size())
                return tr("Could not stage the voice package.");
        }
        if (!output.flush())
            return output.errorString();
        const auto staged = output.fileName();
        Archive voice(archive_read_new(), &archive_read_free);
        archive_read_support_format_zip(voice.get());
        if (archive_read_open_filename(voice.get(), QFile::encodeName(staged).constData(), 65536) != ARCHIVE_OK)
            return archiveError(voice.get());
        const auto script = entry.fileName.chopped(QStringLiteral("_0.voice.zip").size()) + QStringLiteral("_tts.js");
        QSet<QString> seen;
        bool hasScript = false, hasAudio = false;
        qint64 total = 0;
        archive_entry *header = nullptr;
        int status = ARCHIVE_OK;
        while ((status = archive_read_next_header(voice.get(), &header)) == ARCHIVE_OK) {
            if (control && control->isCancelled())
                return tr("Installation cancelled.");
            const auto name = QString::fromUtf8(archive_entry_pathname(header));
            const auto size = archive_entry_size(header);
            if (archive_entry_filetype(header) != AE_IFREG || archive_entry_symlink(header)
                || archive_entry_hardlink(header) || name.isEmpty() || QFileInfo(name).fileName() != name
                || name == QLatin1String(".") || name == QLatin1String("..") || name.contains(u'\\')
                || seen.contains(name) || size < 0 || (size == 0 && name != QLatin1String(".nomedia"))
                || size > 16 * 1024 * 1024
                || total > 128 * 1024 * 1024 - size || seen.size() >= 2048)
                return tr("The voice package contains an invalid entry.");
            seen.insert(name);
            total += size;
            hasScript |= name == script && size <= 1024 * 1024;
            hasAudio |= name.endsWith(QLatin1String(".ogg"), Qt::CaseInsensitive);
            char buffer[65536];
            qint64 count = 0, read = 0;
            while ((count = archive_read_data(voice.get(), buffer, sizeof(buffer))) > 0) {
                if (control && control->isCancelled())
                    return tr("Installation cancelled.");
                read += count;
                if (read > size)
                    return tr("The voice package contains an oversized entry.");
            }
            if (count < 0 || read != size)
                return tr("The voice package is incomplete.");
        }
        if (status != ARCHIVE_EOF || !hasScript || !hasAudio)
            return tr("The voice package must contain its script and audio files.");
        if (control && control->validateStaged) {
            const auto error = control->validateStaged(staged);
            if (!error.isEmpty())
                return error;
        }
        if (entry.timestamp > 0 && !output.setFileTime(QDateTime::fromMSecsSinceEpoch(entry.timestamp, QTimeZone::UTC),
                                                        QFileDevice::FileModificationTime))
            return output.errorString();
        output.close();
        std::unique_lock<std::mutex> lock;
        if (control) {
            lock = std::unique_lock<std::mutex>(control->mutex);
            if (control->cancelled)
                return tr("Installation cancelled.");
        }
        const auto target = QDir(directory).filePath(entry.fileName);
        if (std::rename(QFile::encodeName(staged).constData(), QFile::encodeName(target).constData()) != 0)
            return tr("Could not install the voice package.");
        if (control)
            control->committed = true;
        return {};
    }
    if (entry.fileName.isEmpty() || QFileInfo(entry.fileName).fileName() != entry.fileName
        || !(entry.fileName.endsWith(QLatin1String(".obf"))
             || (entry.type == Type::StarMap && entry.fileName.endsWith(QLatin1String(".stardb")))
             || (entry.type == Type::Font && entry.fileName.endsWith(QLatin1String(".otf")))
              || (entry.type == Type::GeoTiff && entry.fileName.endsWith(QLatin1String(".tif")))
              || (entry.type == Type::Gpx && entry.fileName.endsWith(QLatin1String(".gpx")))
              || (entry.type == Type::Weather && entry.fileName.endsWith(QLatin1String(".tifsqlite")))
             || ((entry.type == Type::Hillshade || entry.type == Type::Slope || entry.type == Type::Sqlite)
                 && entry.fileName.endsWith(QLatin1String(".sqlitedb")))))
        return tr("The map has an invalid file name.");

    const bool raster = entry.type == Type::Hillshade || entry.type == Type::Slope || entry.type == Type::Sqlite;
    const bool direct = raster || entry.type == Type::GeoTiff || entry.type == Type::Gpx;
    Archive reader(archive_read_new(), &archive_read_free);
    if (entry.incremental || entry.type == Type::StarMap || direct) {
        archive_read_support_format_raw(reader.get());
        if (direct)
            archive_read_support_filter_none(reader.get());
        else
            archive_read_support_filter_gzip(reader.get());
    } else {
        archive_read_support_format_zip(reader.get());
    }
    if (archive_read_open_filename(reader.get(), QFile::encodeName(archivePath).constData(), 64 * 1024)
        != ARCHIVE_OK)
        return archiveError(reader.get());

    const auto memberName = entry.archiveName.chopped(4);
    const QDir destination(directory);
    QTemporaryFile output(destination.filePath(QStringLiteral(".extract-XXXXXX")));
    archive_entry *header = nullptr;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        const auto name = QString::fromUtf8(archive_entry_pathname(header));
        if (!entry.incremental && entry.type != Type::StarMap && !direct && name != memberName && name != entry.fileName)
            continue;
        if (output.isOpen() || archive_entry_filetype(header) != AE_IFREG
            || archive_entry_hardlink(header) || archive_entry_symlink(header))
            return tr("The archive contains an invalid map file.");
        // The live feed estimates expanded size as twice the gzip size. Ordinary ZIP entries
        // carry the actual expanded length in their headers.
        constexpr qint64 liveExpansionLimit = 1024LL * 1024 * 1024;
        const bool compressedRaw = entry.incremental || entry.type == Type::StarMap || direct;
        const auto size = direct ? (entry.installedSize > 0 ? entry.installedSize
                                                            : QFileInfo(archivePath).size())
                                 : compressedRaw ? liveExpansionLimit : archive_entry_size(header);
        if (compressedRaw && !direct && archive_filter_code(reader.get(), 0) != ARCHIVE_FILTER_GZIP)
            return tr("The live update is not a gzip archive.");
        if (direct && archive_filter_code(reader.get(), 0) != ARCHIVE_FILTER_NONE)
            return tr("The resource is not a raw file.");
        if (size <= 0 || (!compressedRaw && entry.installedSize > 0 && size != entry.installedSize))
            return tr("The map file size does not match the catalog.");
        if (const auto error = extractMap(reader.get(), output, size, !compressedRaw, control); !error.isEmpty())
            return error;
    }
    if (status != ARCHIVE_EOF)
        return archiveError(reader.get());
    if (!output.isOpen())
        return tr("The archive does not contain the expected map.");
    if (!output.flush())
        return output.errorString();
    if (entry.type == Type::StarMap && entry.installedSize > 0 && output.size() != entry.installedSize)
        return tr("The star catalog size does not match the catalog.");
    if (direct && entry.installedSize > 0 && output.size() != entry.installedSize)
        return tr("The resource size does not match the catalog.");
    if (entry.timestamp > 0
        && !output.setFileTime(QDateTime::fromMSecsSinceEpoch(entry.timestamp, QTimeZone::UTC),
                               QFileDevice::FileModificationTime))
        return output.errorString();
    const auto stagedPath = output.fileName();
    output.close();
    if (entry.incremental && liveTimestamp(stagedPath) != entry.timestamp)
        return tr("The archive does not contain the expected OsmAnd live update.");
    if (entry.type == Type::StarMap) {
        const auto connection = QUuid::createUuid().toString();
        bool valid = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(stagedPath);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            if (db.open()) {
                QSqlQuery query(db);
                valid = query.exec(QStringLiteral(
                    "SELECT name FROM Objects WHERE type NOT IN ('constellations', 'solar_system') "
                    "AND typeof(ra) IN ('integer', 'real') AND ra >= 0 AND ra < 24 "
                    "AND typeof(dec) IN ('integer', 'real') AND dec BETWEEN -90 AND 90 "
                    "AND typeof(mag) IN ('integer', 'real') AND mag <= 6.5 "
                    "AND typeof(name) = 'text' AND length(name) BETWEEN 1 AND 160 "
                    "AND length(trim(name)) > 0 LIMIT 1"))
                    && query.next();
            }
        }
        QSqlDatabase::removeDatabase(connection);
        if (!valid)
            return tr("The archive does not contain a readable star catalog.");
    } else if (raster) {
        const auto connection = QUuid::createUuid().toString();
        bool valid = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(stagedPath);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            if (db.open()) {
                bool bigPlanet = true;
                int minZoom = 0, maxZoom = 17;
                QSqlQuery info(db);
                if (info.exec(QStringLiteral("SELECT * FROM info LIMIT 1")) && info.next()) {
                    const auto record = info.record();
                    const auto numbering = record.indexOf(QStringLiteral("tilenumbering"));
                    if (numbering >= 0)
                        bigPlanet = info.value(numbering).toString().compare(QStringLiteral("BigPlanet"), Qt::CaseInsensitive) == 0;
                    minZoom = bigPlanet ? 0 : 1;
                    const auto minimum = record.indexOf(QStringLiteral("minzoom"));
                    const auto maximum = record.indexOf(QStringLiteral("maxzoom"));
                    if (minimum >= 0) minZoom = info.value(minimum).toInt();
                    if (maximum >= 0) maxZoom = info.value(maximum).toInt();
                }
                const int minimum = std::clamp(bigPlanet ? 17 - maxZoom : minZoom, 0, 30);
                const int maximum = std::clamp(bigPlanet ? 17 - minZoom : maxZoom, minimum, 30);
                QSqlQuery query(db);
                if (query.exec(QStringLiteral("SELECT x,y,z,image FROM tiles WHERE length(image)>0 LIMIT 64"))) {
                    while (query.next()) {
                        const auto storedZoom = query.value(2).toLongLong();
                        if (storedZoom < -13 || storedZoom > 30)
                            continue;
                        const int zoom = bigPlanet ? 17 - int(storedZoom) : int(storedZoom);
                        if (zoom < minimum || zoom > maximum)
                            continue;
                        const auto x = query.value(0).toLongLong(), y = query.value(1).toLongLong();
                        if (x < 0 || y < 0 || x >= (1LL << zoom) || y >= (1LL << zoom))
                            continue;
                        const auto image = OsmAnd::SkiaUtilities::createImageFromData(query.value(3).toByteArray());
                        if (image && image->width() == image->height()
                            && image->width() > 0 && image->width() <= 4096) {
                            valid = true;
                            break;
                        }
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(connection);
        if (!valid)
            return tr("The download does not contain a readable raster map.");
    } else if (entry.type == Type::Weather) {
        const auto connection = QUuid::createUuid().toString();
        bool valid = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(stagedPath);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            if (db.open()) {
                QSqlQuery query(db);
                if (query.exec(QStringLiteral(
                    "SELECT image FROM tiles WHERE z=4 AND x BETWEEN 0 AND 15 AND y BETWEEN 0 AND 15 "
                    "AND typeof(time)='integer' AND typeof(forecastdate)='integer' AND forecastdate>0 "
                    "AND forecastdate%3600000=0 AND typeof(image)='blob' "
                    "AND length(image) BETWEEN 1 AND 16777216 LIMIT 64"))) {
                    static std::once_flag registered;
                    std::call_once(registered, [] { GDALAllRegister(); });
                    while (query.next() && !valid) {
                        auto image = query.value(0).toByteArray();
                        const auto virtualPath = QByteArray("/vsimem/osmlin-weather-")
                            + QUuid::createUuid().toByteArray() + QByteArray(".tif");
                        auto *memory = VSIFileFromMemBuffer(virtualPath.constData(),
                            reinterpret_cast<GByte *>(image.data()), image.size(), FALSE);
                        if (!memory)
                            continue;
                        VSIFCloseL(memory);
                        const char *drivers[] = {"GTiff", nullptr};
                        auto *tile = static_cast<GDALDataset *>(GDALOpenEx(
                            virtualPath.constData(), GDAL_OF_RASTER, drivers, nullptr, nullptr));
                        if (tile) {
                            valid = tile->GetRasterXSize() > 0 && tile->GetRasterXSize() <= 4096
                                && tile->GetRasterYSize() > 0 && tile->GetRasterYSize() <= 4096
                                && tile->GetRasterCount() > 0;
                            GDALClose(tile);
                        }
                        VSIUnlink(virtualPath.constData());
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(connection);
        if (!valid)
            return tr("The archive does not contain a readable weather forecast.");
    } else if (entry.type == Type::GeoTiff) {
        if (!validElevationFile(stagedPath))
            return tr("The download does not contain a readable Web Mercator elevation GeoTIFF.");
    } else if (entry.type == Type::Gpx) {
        QFile xmlFile(stagedPath);
        if (!xmlFile.open(QIODevice::ReadOnly))
            return tr("The download does not contain a readable GPX track.");
        QXmlStreamReader xml(&xmlFile);
        if (!xml.readNextStartElement() || xml.name() != QLatin1String("gpx"))
            return tr("The download does not contain a readable GPX track.");
        while (!xml.atEnd())
            xml.readNext();
        if (xml.hasError())
            return tr("The download does not contain a readable GPX track.");
        const auto gpx = OsmAnd::GpxDocument::loadFrom(stagedPath);
        bool content = gpx && !gpx->points.isEmpty();
        if (gpx) {
            for (const auto &route : gpx->routes)
                content |= route && !route->points.isEmpty();
            for (const auto &track : gpx->tracks)
                if (track)
                    for (const auto &segment : track->segments)
                        content |= segment && !segment->points.isEmpty();
        }
        if (!content)
            return tr("The download does not contain a readable GPX track.");
    } else if (entry.type == Type::Font) {
        if (!OsmAnd::ITypefaceFinder::Typeface::fromFile(QFile::encodeName(stagedPath).constData()))
            return tr("The archive does not contain a readable font.");
    } else if (!entry.incremental && installedTimestamp(stagedPath) <= 0)
        return tr("The archive does not contain a readable OsmAnd map.");

    if (control && control->validateStaged) {
        const auto error = control->validateStaged(stagedPath);
        if (!error.isEmpty())
            return error;
    }
    // Both files live in the same directory. Linux rename replaces the target atomically.
    const auto targetPath = destination.filePath(entry.fileName);
    std::unique_lock<std::mutex> lock;
    if (control) {
        lock = std::unique_lock<std::mutex>(control->mutex);
        if (control->cancelled)
            return tr("Installation cancelled.");
    }
    if (control && control->protectTrack) {
        // Tracks are editable outside this process. A digest check followed by
        // rename cannot protect an edit made between those two operations.
        // Require an explicit move of the old track before installing another.
        int directoryFd = AT_FDCWD;
        if (!entry.subfolder.isEmpty()) {
            // Create and walk the subfolder relative to handles without following links, then rename
            // relative to the final handle, so a swapped component cannot redirect the install.
            directoryFd = open(QFile::encodeName(directory).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            for (const auto &part : entry.subfolder.split(u'/')) {
                if (directoryFd < 0)
                    break;
                const auto name = QFile::encodeName(part);
                if (mkdirat(directoryFd, name.constData(), 0755) != 0 && errno != EEXIST) {
                    close(directoryFd);
                    directoryFd = -1;
                    break;
                }
                const int next = openat(directoryFd, name.constData(),
                                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                close(directoryFd);
                directoryFd = next;
            }
            if (directoryFd < 0)
                return tr("The track subfolder is not a plain directory.");
        }
        const auto targetName = QFile::encodeName(directoryFd == AT_FDCWD ? targetPath : entry.fileName);
        const int renamed = syscall(SYS_renameat2, AT_FDCWD, QFile::encodeName(stagedPath).constData(),
                                    directoryFd, targetName.constData(), RENAME_NOREPLACE);
        if (directoryFd != AT_FDCWD)
            close(directoryFd);
        if (renamed != 0)
            return tr("The track could not be installed without replacing an existing file.");
        control->committed = true;
        return {};
    }
    if (std::rename(QFile::encodeName(stagedPath).constData(), QFile::encodeName(targetPath).constData()) != 0) {
        const auto error = std::error_code(errno, std::generic_category());
        return tr("Could not install %1: %2").arg(entry.fileName, QString::fromStdString(error.message()));
    }
    if (control)
        control->committed = true;
    return {};
}
