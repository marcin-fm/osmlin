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

const QRegularExpression &livePatchPattern()
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A([^/\\]+)_(\d{2}_(?:0[1-9]|1[0-2])_(?:[0-2]\d|3[01]))\.obf\z)"),
                                            QRegularExpression::CaseInsensitiveOption);
    return pattern;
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

MapCatalog::Type MapCatalog::fileType(const QString &name)
{
    if (name.endsWith(QLatin1String("_0.voice.zip"), Qt::CaseInsensitive))
        return Type::Voice;
    if (name.endsWith(QLatin1String(".road.obf"), Qt::CaseInsensitive))
        return Type::Roads;
    if (name.endsWith(QLatin1String(".srtm.obf"), Qt::CaseInsensitive)
        || name.endsWith(QLatin1String(".srtmf.obf"), Qt::CaseInsensitive))
        return Type::Contours;
    if (name.endsWith(QLatin1String(".wiki.obf"), Qt::CaseInsensitive))
        return Type::Wikipedia;
    if (name.endsWith(QLatin1String(".depth.obf"), Qt::CaseInsensitive))
        return Type::Depth;
    if (name.endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
        return Type::Travel;
    if (name.endsWith(QLatin1String(".stardb"), Qt::CaseInsensitive))
        return Type::StarMap;
    if (name.endsWith(QLatin1String(".otf"), Qt::CaseInsensitive))
        return Type::Font;
    if (name.endsWith(QLatin1String(".sqlitedb"), Qt::CaseInsensitive))
        return Type::Sqlite;
    if (name.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive))
        return Type::GeoTiff;
    if (name.endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive))
        return Type::Gpx;
    if (name.endsWith(QLatin1String(".tifsqlite"), Qt::CaseInsensitive))
        return Type::Weather;
    return Type::Standard;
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

QString MapCatalog::typeLabel(Type type)
{
    switch (type) {
    case Type::Standard: return tr("Standard maps");
    case Type::Roads: return tr("Roads only");
    case Type::Contours: return tr("Contour lines");
    case Type::Wikipedia: return tr("Wikipedia");
    case Type::Depth: return tr("Depth maps");
    case Type::Travel: return tr("Travel guides");
    case Type::StarMap: return tr("Star maps");
    case Type::Font: return tr("Fonts");
    case Type::Hillshade: return tr("Hillshade maps");
    case Type::Slope: return tr("Slope maps");
    case Type::Sqlite: return tr("Online maps");
    case Type::DepthContour: return tr("Depth contours");
    case Type::GeoTiff: return tr("Elevation maps");
    case Type::Gpx: return tr("GPX tracks");
    case Type::Weather: return tr("Weather forecasts");
    case Type::Voice: return tr("Recorded voices");
    }
    return {};
}

QString MapCatalog::fileTitle(const QString &name)
{
    auto title = QFileInfo(name).completeBaseName();
    const auto type = fileType(name);
    const bool feet = title.endsWith(QLatin1String(".srtmf"), Qt::CaseInsensitive);
    if (type == Type::Roads || type == Type::Wikipedia)
        title.chop(5);
    if (type == Type::Depth)
        title.chop(6);
    if (type == Type::Travel)
        title.chop(7);
    if (type == Type::Contours)
        title.chop(feet ? 6 : 5);
    title.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (type == Type::Contours)
        return feet ? tr("%1 (feet)").arg(title) : tr("%1 (meters)").arg(title);
    return title;
}

MapCatalog::Index MapCatalog::readIndex(const QByteArray &gzip)
{
    Archive reader(archive_read_new(), &archive_read_free);
    archive_read_support_filter_gzip(reader.get());
    archive_read_support_format_raw(reader.get());
    archive_entry *header = nullptr;
    if (archive_read_open_memory(reader.get(), gzip.constData(), size_t(gzip.size())) != ARCHIVE_OK
        || archive_read_next_header(reader.get(), &header) != ARCHIVE_OK
        || archive_filter_code(reader.get(), 0) != ARCHIVE_FILTER_GZIP)
        return {{}, tr("The map catalog is not a readable gzip file.")};

    QByteArray data;
    char buffer[32768];
    la_ssize_t count;
    while ((count = archive_read_data(reader.get(), buffer, sizeof(buffer))) > 0) {
        data.append(buffer, count);
        if (data.size() > 32 * 1024 * 1024)
            return {{}, tr("The map catalog is too large.")};
    }
    if (count < 0)
        return {{}, archiveError(reader.get())};

    QXmlStreamReader xml(data);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("osmand_regions"))
        return {{}, tr("The server did not return an OsmAnd map catalog.")};

    static const QRegularExpression obfName(
        QStringLiteral(R"(^([A-Za-z0-9][A-Za-z0-9_.-]*)_2(\.(?:road|srtm|srtmf|wiki|depth|travel))?\.obf\.zip$)"));
    const QHash<QString, Type> types{
        {QStringLiteral("map"), Type::Standard},
        {QStringLiteral("road_map"), Type::Roads},
        {QStringLiteral("srtm_map"), Type::Contours},
        {QStringLiteral("wikimap"), Type::Wikipedia},
        {QStringLiteral("depthmap"), Type::Depth},
        {QStringLiteral("depth"), Type::DepthContour},
        {QStringLiteral("travel"), Type::Travel},
        {QStringLiteral("starmap"), Type::StarMap},
        {QStringLiteral("fonts"), Type::Font},
        {QStringLiteral("hillshade"), Type::Hillshade},
        {QStringLiteral("slope"), Type::Slope},
        {QStringLiteral("sqlite"), Type::Sqlite},
        {QStringLiteral("geotiff"), Type::GeoTiff},
        {QStringLiteral("gpx"), Type::Gpx},
        {QStringLiteral("weather"), Type::Weather},
        {QStringLiteral("voice"), Type::Voice},
    };
    Index index;
    QSet<QString> seen;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        const auto attributes = xml.attributes();
        const auto tag = attributes.value(QStringLiteral("type")).toString();
        const auto type = types.constFind(tag);
        if ((type != types.cend() || tag == QLatin1String("deleted_map"))
            && attributes.value(QStringLiteral("isHidden")) != QLatin1String("true")) {
            const auto name = attributes.value(QStringLiteral("name")).toString();
            if (type != types.cend() && *type == Type::Voice) {
                static const QRegularExpression voiceName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_-]*_0\.voice\.zip\z)"));
                if (voiceName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    index.entries.append({fileTitle(name), name, name,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::Voice, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            if (type != types.cend() && *type == Type::Weather) {
                static const QRegularExpression weatherName(QStringLiteral(R"(\AWeather_[A-Za-z0-9][A-Za-z0-9_.-]*\.tifsqlite\.zip\z)"));
                if (weatherName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    const auto localName = name.mid(8).chopped(4);
                    index.entries.append({fileTitle(localName), name, localName,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::Weather, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            if (type != types.cend() && *type == Type::Gpx) {
                static const QRegularExpression gpxName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.gpx\z)"));
                if (gpxName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    index.entries.append({fileTitle(name), name, name,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::Gpx, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            if (type != types.cend() && *type == Type::GeoTiff) {
                static const QRegularExpression tifName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.tif\z)"));
                if (tifName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    auto localName = name;
                    localName.replace(u'_', u' ');
                    index.entries.append({fileTitle(localName), name, localName,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::GeoTiff, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            if (type != types.cend() && (*type == Type::Hillshade || *type == Type::Slope
                                        || *type == Type::Sqlite || *type == Type::Standard)) {
                static const QRegularExpression sqliteName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.sqlitedb\z)"));
                if (sqliteName.match(name).hasMatch()) {
                    if (!seen.contains(name)) {
                        seen.insert(name);
                        const auto resourceType = *type == Type::Standard ? Type::Sqlite : *type;
                        auto localName = name;
                        if (resourceType == Type::Hillshade || resourceType == Type::Slope) {
                            const auto prefix = resourceType == Type::Hillshade ? QStringLiteral("Hillshade") : QStringLiteral("Slope");
                            auto base = name.chopped(9);
                            if (base.startsWith(prefix + u'_', Qt::CaseSensitive))
                                base.remove(0, prefix.size() + 1);
                            localName = prefix + u' ' + base.replace(u'_', u' ') + QStringLiteral(".sqlitedb");
                        }
                        index.entries.append({fileTitle(localName), name, localName,
                            attributes.value(QStringLiteral("containerSize")).toLongLong(),
                            attributes.value(QStringLiteral("contentSize")).toLongLong(),
                            attributes.value(QStringLiteral("timestamp")).toLongLong(), resourceType, false,
                            attributes.value(QStringLiteral("description")).toString()});
                    }
                    continue;
                }
            }
            if (type != types.cend() && *type == Type::Font) {
                static const QRegularExpression fontName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.otf\.zip\z)"));
                if (fontName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    const auto localName = name.chopped(4);
                    index.entries.append({fileTitle(localName), name, localName,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::Font, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            if (type != types.cend() && *type == Type::StarMap) {
                static const QRegularExpression starName(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.stardb\.gz\z)"));
                if (starName.match(name).hasMatch() && !seen.contains(name)) {
                    seen.insert(name);
                    const auto localName = name.chopped(3);
                    index.entries.append({fileTitle(localName), name, localName,
                        attributes.value(QStringLiteral("containerSize")).toLongLong(),
                        attributes.value(QStringLiteral("contentSize")).toLongLong(),
                        attributes.value(QStringLiteral("timestamp")).toLongLong(), Type::StarMap, false,
                        attributes.value(QStringLiteral("description")).toString()});
                }
                continue;
            }
            const auto match = obfName.match(name);
            const auto localName = match.captured(1) + match.captured(2) + QStringLiteral(".obf");
            const auto resourceType = fileType(localName);
            const bool accepted = tag == QLatin1String("deleted_map")
                ? (resourceType == Type::Standard || resourceType == Type::Roads)
                : resourceType == *type || (*type == Type::DepthContour && resourceType == Type::Standard);
            if (match.hasMatch() && accepted && !seen.contains(name)) {
                seen.insert(name);
                index.entries.append({fileTitle(localName), name, localName,
                    attributes.value(QStringLiteral("containerSize")).toLongLong(),
                    attributes.value(QStringLiteral("contentSize")).toLongLong(),
                    attributes.value(QStringLiteral("timestamp")).toLongLong(),
                    tag == QLatin1String("depth") ? Type::DepthContour : resourceType, false,
                    attributes.value(QStringLiteral("description")).toString()});
                index.entries.last().deprecated = tag == QLatin1String("deleted_map");
            }
        }
    }
    if (xml.hasError())
        return {{}, xml.errorString()};
    std::sort(index.entries.begin(), index.entries.end(), [](const Entry &left, const Entry &right) {
        return left.title.compare(right.title, Qt::CaseInsensitive) < 0;
    });
    return index;
}

QString MapCatalog::liveRegion(const QString &baseMap)
{
    const auto type = fileType(baseMap);
    if (QFileInfo(baseMap).fileName() != baseMap || baseMap.contains(u'\\')
        || !baseMap.endsWith(QLatin1String(".obf"), Qt::CaseInsensitive)
        || !livePatchRegion(baseMap).isEmpty()
        || (type != Type::Standard && type != Type::Roads))
        return {};
    return baseMap.chopped(type == Type::Roads ? 9 : 4);
}

QString MapCatalog::livePatchRegion(const QString &name)
{
    if (!name.endsWith(QLatin1String(".live.obf"), Qt::CaseInsensitive))
        return {};
    return livePatchPattern().match(name.chopped(9) + QStringLiteral(".obf")).captured(1);
}

QUrl MapCatalog::liveIndexUrl(QUrl endpoint, const QString &region, qint64 since)
{
    QUrlQuery query(endpoint);
    query.addQueryItem(QStringLiteral("aosmc"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("timestamp"), QString::number(since));
    query.addQueryItem(QStringLiteral("file"), region);
    endpoint.setQuery(query);
    return endpoint;
}

MapCatalog::Index MapCatalog::readLiveIndex(const QByteArray &data, const QString &region, qint64 since)
{
    struct Month {
        Entry monthly;
        QList<Entry> daily;
    };
    QMap<QString, Month> months;
    QSet<QString> seen;
    QXmlStreamReader xml(data);
    if (!xml.readNextStartElement() || xml.name() != u"updates")
        return {{}, tr("The server did not return an OsmAnd live update list.")};
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != u"update")
            continue;
        const auto attrs = xml.attributes();
        const auto date = attrs.value(QStringLiteral("updateDate")).toString();
        const auto archive = attrs.value(QStringLiteral("name")).toString();
        const auto timestamp = attrs.value(QStringLiteral("timestamp")).toLongLong();
        const auto expanded = attrs.value(QStringLiteral("contentSize")).toLongLong();
        const auto compressed = attrs.value(QStringLiteral("containerSize")).toLongLong();
        const auto match = livePatchPattern().match(archive.chopped(3));
        if (!archive.endsWith(QLatin1String(".obf.gz")) || !match.hasMatch()
            || match.captured(1).compare(region, Qt::CaseInsensitive) != 0
            || match.captured(2) != date || timestamp <= 0 || expanded <= 0 || compressed <= 0
            || seen.contains(date))
            return {{}, tr("The live update list contains an invalid entry.")};
        seen.insert(date);
        if (timestamp <= since)
            continue;
        Entry entry{tr("%1 (%2)").arg(fileTitle(region + QStringLiteral(".obf")), date), archive,
                    region + u'_' + date + QStringLiteral(".live.obf"), compressed, expanded,
                    timestamp, Type::Standard, true};
        auto &month = months[date.left(5)];
        if (date.endsWith(QLatin1String("_00")))
            month.monthly = std::move(entry);
        else
            month.daily.append(std::move(entry));
    }
    if (xml.hasError())
        return {{}, xml.errorString()};

    Index index;
    for (auto month = months.begin(); month != months.end(); ++month) {
        const bool current = std::next(month) == months.end();
        const bool dailyOnly = current && !month->daily.isEmpty() && month->daily.size() <= 3;
        if (!dailyOnly) {
            if (month->monthly.archiveName.isEmpty())
                return {{}, tr("A monthly live update is missing. Update the full map first.")};
            index.entries.append(month->monthly);
        }
        std::sort(month->daily.begin(), month->daily.end(), [](const Entry &a, const Entry &b) {
            return a.timestamp < b.timestamp;
        });
        for (const auto &day : std::as_const(month->daily)) {
            if (day.timestamp > (index.entries.isEmpty() ? since : index.entries.constLast().timestamp))
                index.entries.append(day);
        }
    }
    return index;
}

QUrl MapCatalog::downloadUrl(QUrl endpoint, const Entry &entry)
{
    if (!entry.sourceUrl.isEmpty())
        return entry.sourceUrl;
    QUrlQuery query(endpoint);
    query.addQueryItem(QStringLiteral("file"), entry.archiveName);
    if (entry.incremental) {
        query.addQueryItem(QStringLiteral("aosmc"), QStringLiteral("yes"));
        endpoint.setQuery(query);
        return endpoint;
    }
    query.addQueryItem(QStringLiteral("event"), QStringLiteral("2"));
    if (entry.type == Type::Roads)
        query.addQueryItem(QStringLiteral("road"), QStringLiteral("yes"));
    if (entry.type == Type::Contours)
        query.addQueryItem(QStringLiteral("srtmcountry"), QStringLiteral("yes"));
    if (entry.type == Type::Wikipedia)
        query.addQueryItem(QStringLiteral("wiki"), QStringLiteral("yes"));
    if (entry.type == Type::Depth)
        query.addQueryItem(QStringLiteral("depth"), QStringLiteral("yes"));
    if (entry.type == Type::DepthContour)
        query.addQueryItem(QStringLiteral("inapp"), QStringLiteral("depth"));
    if (entry.type == Type::Travel)
        query.addQueryItem(QStringLiteral("wikivoyage"), QStringLiteral("yes"));
    if (entry.type == Type::Font)
        query.addQueryItem(QStringLiteral("fonts"), QStringLiteral("yes"));
    if (entry.type == Type::Hillshade)
        query.addQueryItem(QStringLiteral("hillshade"), QStringLiteral("yes"));
    if (entry.type == Type::Slope)
        query.addQueryItem(QStringLiteral("slope"), QStringLiteral("yes"));
    if (entry.type == Type::GeoTiff)
        query.addQueryItem(QStringLiteral("heightmap"), QStringLiteral("yes"));
    if (entry.type == Type::Gpx)
        query.addQueryItem(QStringLiteral("gpx"), QStringLiteral("yes"));
    if (entry.type == Type::Weather)
        query.addQueryItem(QStringLiteral("weather"), QStringLiteral("yes"));
    endpoint.setQuery(query);
    return endpoint;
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
