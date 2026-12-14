#include "MapCatalog.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <memory>
#include <utility>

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
