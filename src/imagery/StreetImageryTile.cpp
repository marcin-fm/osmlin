#include "MapillaryTile.h"
#include "PanoramaxTile.h"

#include <proto/vector_tile.pb.h>

#include <QHash>
#include <QRegularExpression>
#include <QTimeZone>
#include <QVariant>

#include <cmath>
#include <limits>
#include <utility>

namespace {

using OsmAnd::VectorTile::Tile_Feature;
using OsmAnd::VectorTile::Tile_Layer;
using OsmAnd::VectorTile::Tile_Value;

constexpr quint32 MaxExtent = 1 << 20;
constexpr int MaxGeometryWords = 1 << 17;
constexpr double Pi = 3.14159265358979323846;

QVariant propertyValue(const Tile_Value &value)
{
    if (value.has_string_value()) {
        const auto &text = value.string_value();
        if (text.size() <= 1024)
            return QString::fromUtf8(text.data(), qsizetype(text.size()));
    }
    if (value.has_double_value())
        return value.double_value();
    if (value.has_float_value())
        return double(value.float_value());
    if (value.has_int_value())
        return qlonglong(value.int_value());
    if (value.has_uint_value())
        return qulonglong(value.uint_value());
    if (value.has_sint_value())
        return qlonglong(value.sint_value());
    if (value.has_bool_value())
        return value.bool_value();
    return {};
}

QHash<QString, QVariant> properties(const Tile_Layer &layer, const Tile_Feature &feature)
{
    QHash<QString, QVariant> result;
    if (feature.tags_size() % 2 != 0)
        return result;
    for (int i = 0; i < feature.tags_size(); i += 2) {
        const auto key = feature.tags(i);
        const auto value = feature.tags(i + 1);
        if (key >= quint32(layer.keys_size()) || value >= quint32(layer.values_size()))
            return {};
        const auto &name = layer.keys(int(key));
        if (name == "id" || name == "ts" || name == "date" || name == "heading"
            || name == "first_sequence" || name == "account_id" || name == "type"
            || name == "captured_at" || name == "compass_angle" || name == "sequence_id"
            || name == "creator_id" || name == "is_pano") {
            result.insert(QString::fromLatin1(name.data(), qsizetype(name.size())),
                          propertyValue(layer.values(int(value))));
        }
    }
    return result;
}

QDateTime mapillaryCaptureTime(const QVariant &rawTimestamp)
{
    qlonglong timestamp = 0;
    if (rawTimestamp.metaType().id() == QMetaType::Double) {
        const double value = rawTimestamp.toDouble();
        if (!std::isfinite(value) || value < 0 || value >= 0x1p63)
            return {};
        timestamp = qlonglong(value);
    } else if (rawTimestamp.metaType().id() == QMetaType::ULongLong) {
        const auto value = rawTimestamp.toULongLong();
        if (value > quint64(std::numeric_limits<qlonglong>::max()))
            return {};
        timestamp = qlonglong(value);
    } else if (rawTimestamp.metaType().id() == QMetaType::LongLong) {
        timestamp = rawTimestamp.toLongLong();
    } else {
        return {};
    }
    return timestamp < 0 ? QDateTime{} : QDateTime::fromMSecsSinceEpoch(timestamp, QTimeZone::utc());
}

double radiansToDegrees(double radians)
{
    return radians * 180 / Pi;
}

QGeoCoordinate coordinate(int x, int y, int count, double extent, qint64 dx, qint64 dy)
{
    const double east = (x + dx / extent) / count;
    const double south = (y + dy / extent) / count;
    return QGeoCoordinate(radiansToDegrees(std::atan(std::sinh(Pi * (1 - 2 * south)))),
                          360 * (east - std::floor(east)) - 180);
}

qint64 zigzag(quint32 value)
{
    return qint64(value >> 1) ^ -qint64(value & 1);
}

QList<QList<QGeoCoordinate>> geometry(const Tile_Feature &feature, bool points,
                                     int tileX, int tileY, int count, quint32 extent)
{
    const int size = feature.geometry_size();
    if (size == 0 || size > MaxGeometryWords)
        return {};

    QList<QList<QGeoCoordinate>> paths;
    qint64 x = 0;
    qint64 y = 0;
    int i = 0;
    while (i < size) {
        const quint32 word = feature.geometry(i++);
        const quint32 command = word & 7;
        const quint32 repetitions = word >> 3;
        if (repetitions == 0 || repetitions > quint32((size - i) / 2))
            return {};
        if (command == 1) {
            if (!points && (repetitions != 1 || (!paths.isEmpty() && paths.last().size() < 2)))
                return {};
            paths.append(QList<QGeoCoordinate>{});
        } else if (command != 2 || points || paths.isEmpty() || paths.last().size() != 1) {
            return {};
        }
        for (quint32 step = 0; step < repetitions; ++step) {
            x += zigzag(feature.geometry(i++));
            y += zigzag(feature.geometry(i++));
            // MVT clipping may leave a buffer immediately outside the tile.
            if (x < -qint64(extent) || x > 2 * qint64(extent)
                || y < -qint64(extent) || y > 2 * qint64(extent))
                return {};
            paths.last().append(coordinate(tileX, tileY, count, extent, x, y));
        }
    }
    if (!points && paths.last().size() < 2)
        return {};
    return paths;
}

QDateTime captureTime(const QVariant &value)
{
    const auto type = value.metaType().id();
    if (type == QMetaType::LongLong)
        return QDateTime::fromMSecsSinceEpoch(value.toLongLong(), QTimeZone::utc());
    if (type == QMetaType::ULongLong) {
        const auto millis = value.toULongLong();
        return millis <= quint64(std::numeric_limits<qint64>::max())
            ? QDateTime::fromMSecsSinceEpoch(qint64(millis), QTimeZone::utc()) : QDateTime{};
    }
    if (type == QMetaType::Double) {
        const double millis = value.toDouble();
        if (std::isfinite(millis) && millis >= -0x1p63 && millis < 0x1p63)
            return QDateTime::fromMSecsSinceEpoch(qint64(millis), QTimeZone::utc());
        return {};
    }
    if (type != QMetaType::QString)
        return {};
    const QString text = value.toString().trimmed();
    if (text.size() == 10)
        return QDateTime(QDate::fromString(text, Qt::ISODate), QTime(0, 0), QTimeZone::utc());

    static const QRegularExpression stamp(
        QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})(?:[T ](\\d{2}:\\d{2})(?::(\\d{2}))?"
                       "(?:\\.(\\d+))?)?\\s*(Z|[+-]\\d{2}(?::?\\d{2})?)?$"));
    const auto match = stamp.match(text);
    if (!match.hasMatch())
        return {};
    const QString hoursMinutes = match.captured(2).isEmpty() ? QStringLiteral("00:00") : match.captured(2);
    const QString seconds = match.captured(3).isEmpty() ? QStringLiteral("00") : match.captured(3);
    const QString millis = match.captured(4).left(3).leftJustified(3, QLatin1Char('0'));
    const QString offset = match.captured(5);
    int offsetSeconds = 0;
    if (!offset.isEmpty() && offset != QStringLiteral("Z")) {
        QString digits = offset.mid(1);
        digits.remove(QLatin1Char(':'));
        const int minutes = digits.left(2).toInt() * 60
            + (digits.size() == 4 ? digits.mid(2).toInt() : 0);
        if (minutes > 18 * 60)
            return {};
        offsetSeconds = minutes * 60 * (offset.startsWith(QLatin1Char('-')) ? -1 : 1);
    }
    const auto utc = QDateTime::fromString(match.captured(1) + u'T' + hoursMinutes + u':'
                                            + seconds + u'.' + millis + u'Z', Qt::ISODateWithMs);
    return utc.isValid() ? utc.addSecs(-offsetSeconds) : QDateTime{};
}

QDate captureDate(const QVariant &timestamp, const QVariant &date)
{
    if (timestamp.isValid())
        return {};
    static const QRegularExpression dateOnly(
        QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})\\s*(?:Z|[+-]\\d{2}(?::?\\d{2})?)?$"));
    const auto match = dateOnly.match(date.toString().trimmed());
    return match.hasMatch() ? QDate::fromString(match.captured(1), Qt::ISODate) : QDate{};
}

QString mapillaryCreatorId(const QVariant &value)
{
    switch (value.metaType().id()) {
    case QMetaType::QString:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
        return value.toString();
    default:
        return {};
    }
}

}

std::optional<Panoramax::Tile> Panoramax::decodeTile(const QByteArray &bytes, int zoom, int x, int y)
{
    if ((zoom != SequenceZoom && zoom != PictureZoom) || bytes.size() > MaxTileBytes)
        return std::nullopt;
    const int count = 1 << zoom;
    if (x < 0 || x >= count || y < 0 || y >= count)
        return std::nullopt;
    OsmAnd::VectorTile::Tile source;
    if (!source.ParseFromArray(bytes.constData(), int(bytes.size())))
        return std::nullopt;

    Tile result;
    for (const auto &layer : source.layers()) {
        const bool pictures = zoom == PictureZoom && layer.name() == "pictures";
        const bool sequences = layer.name() == "sequences";
        if ((!pictures && !sequences) || layer.extent() == 0 || layer.extent() > MaxExtent)
            continue;
        for (const auto &feature : layer.features()) {
            if (pictures && feature.type() == OsmAnd::VectorTile::Tile_GeomType_POINT) {
                const auto tags = properties(layer, feature);
                StreetImagery::Picture picture;
                picture.id = tags.value(QStringLiteral("id")).toString();
                if (picture.id.isEmpty() || picture.id.size() > 128)
                    continue;
                const auto paths = geometry(feature, true, x, y, count, layer.extent());
                if (paths.isEmpty())
                    continue;
                const auto headingValue = tags.value(QStringLiteral("heading"));
                const auto headingType = headingValue.metaType().id();
                if (headingType == QMetaType::Double || headingType == QMetaType::LongLong
                    || headingType == QMetaType::ULongLong) {
                    const double heading = headingValue.toDouble();
                    if (std::isfinite(heading))
                        picture.heading = heading;
                }
                const auto timestamp = tags.value(QStringLiteral("ts"));
                picture.capturedAt = captureTime(timestamp.isValid() ? timestamp : tags.value(QStringLiteral("date")));
                picture.capturedOn = captureDate(timestamp, tags.value(QStringLiteral("date")));
                picture.sequenceId = tags.value(QStringLiteral("first_sequence")).toString();
                picture.accountId = tags.value(QStringLiteral("account_id")).toString();
                picture.panorama = tags.value(QStringLiteral("type")).toString().compare(
                    QStringLiteral("equirectangular"), Qt::CaseInsensitive) == 0;
                for (const auto &path : paths) {
                    for (const auto &point : path) {
                        picture.coordinate = point;
                        result.pictures.append(picture);
                    }
                }
            } else if (sequences && feature.type() == OsmAnd::VectorTile::Tile_GeomType_LINESTRING) {
                const auto tags = properties(layer, feature);
                auto paths = geometry(feature, false, x, y, count, layer.extent());
                const auto timestamp = tags.value(QStringLiteral("ts"));
                const auto value = tags.value(QStringLiteral("date"));
                const QDate date = captureDate(timestamp, value);
                const QDateTime instant = captureTime(timestamp.isValid() ? timestamp : value);
                const QString account = tags.value(QStringLiteral("account_id")).toString();
                const bool panorama = tags.value(QStringLiteral("type")).toString().compare(
                    QStringLiteral("equirectangular"), Qt::CaseInsensitive) == 0;
                for (auto &path : paths)
                    result.sequences.append({std::move(path), date, account, instant, panorama});
            }
        }
    }
    return result;
}

bool Mapillary::Filters::accepts(const StreetImagery::Picture &picture) const
{
    const auto date = picture.capturedAt.toLocalTime().date();
    if (!date.isValid() && (from.isValid() || through.isValid()))
        return false;
    return (!panoramaOnly || picture.panorama) && (!from.isValid() || date >= from)
        && (!through.isValid() || date <= through);
}

std::optional<StreetImagery::Tile> Mapillary::decodeTile(const QByteArray &bytes, int zoom, int x, int y)
{
    if ((zoom != SequenceZoom && zoom != ImageZoom) || bytes.size() > StreetImagery::MaxTileBytes)
        return std::nullopt;
    const int count = 1 << zoom;
    if (x < 0 || x >= count || y < 0 || y >= count)
        return std::nullopt;
    OsmAnd::VectorTile::Tile source;
    if (!source.ParseFromArray(bytes.constData(), int(bytes.size())))
        return std::nullopt;

    StreetImagery::Tile result;
    for (const auto &layer : source.layers()) {
        const bool images = zoom == ImageZoom && layer.name() == "image";
        const bool sequences = layer.name() == "sequence";
        if ((!images && !sequences) || layer.extent() != 4096)
            continue;
        for (const auto &feature : layer.features()) {
            if (images && feature.type() == OsmAnd::VectorTile::Tile_GeomType_POINT) {
                const auto tags = properties(layer, feature);
                StreetImagery::Picture picture;
                picture.id = tags.value(QStringLiteral("id")).toString();
                const auto sequenceId = tags.value(QStringLiteral("sequence_id"));
                picture.sequenceId = sequenceId.toString();
                picture.accountId = mapillaryCreatorId(tags.value(QStringLiteral("creator_id")));
                const auto headingValue = tags.value(QStringLiteral("compass_angle"));
                const auto headingType = headingValue.metaType().id();
                const bool hasHeading = headingType == QMetaType::Double || headingType == QMetaType::LongLong
                    || headingType == QMetaType::ULongLong;
                const double heading = headingValue.toDouble();
                picture.capturedAt = mapillaryCaptureTime(tags.value(QStringLiteral("captured_at")));
                const auto panorama = tags.value(QStringLiteral("is_pano"));
                if (picture.id.isEmpty() || picture.id.size() > 128
                    || (tags.contains(QStringLiteral("sequence_id")) && sequenceId.metaType().id() != QMetaType::QString)
                    || !hasHeading || !std::isfinite(heading) || !picture.capturedAt.isValid()
                    || panorama.metaType().id() != QMetaType::Bool) {
                    continue;
                }
                picture.heading = heading;
                picture.panorama = panorama.toBool();
                const auto paths = geometry(feature, true, x, y, count, layer.extent());
                for (const auto &path : paths) {
                    for (const auto &point : path) {
                        picture.coordinate = point;
                        result.pictures.append(picture);
                    }
                }
            } else if (sequences && feature.type() == OsmAnd::VectorTile::Tile_GeomType_LINESTRING) {
                const auto tags = properties(layer, feature);
                const auto capturedAt = mapillaryCaptureTime(tags.value(QStringLiteral("captured_at")));
                const auto rawPanorama = tags.value(QStringLiteral("is_pano"));
                const std::optional<bool> panorama = rawPanorama.metaType().id() == QMetaType::Bool
                    ? std::optional<bool>(rawPanorama.toBool()) : std::nullopt;
                const auto account = mapillaryCreatorId(tags.value(QStringLiteral("creator_id")));
                auto paths = geometry(feature, false, x, y, count, layer.extent());
                for (auto &path : paths)
                    result.sequences.append({std::move(path), {}, account, capturedAt, panorama});
            }
        }
    }
    return result;
}
