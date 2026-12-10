#include <OsmAndCore/QtExtensions.h>

#include "Tracks.h"
#include "KmlImport.h"
#include "TrackWaypoints.h"
#include "TrackSegments.h"
#include "TrackFilter.h"
#include "TrackSlope.h"
#include "TrackActivity.h"
#include "TrackOrganization.h"
#include "RouteInfoSegments.h"
#include "ElevationAnalysis.h"

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <GeographicLib/Geodesic.hpp>

double ElevationAnalysis::distance(const QPointF &a, const QPointF &b)
{
    return OsmAnd::Utilities::distance(a.x(), a.y(), b.x(), b.y());
}

#include <QBuffer>
#include <QColor>
#include <QCryptographicHash>
#include <QtConcurrentRun>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QLocale>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThreadPool>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>
#include <utility>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
// A destination created after validation must survive the rename, including an empty directory.
bool renameWithoutReplacement(const QString &source, const QString &destination)
{
    const auto from = QFile::encodeName(source);
    const auto to = QFile::encodeName(destination);
    return syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(),
                   RENAME_NOREPLACE) == 0;
}

bool copyGpx(const QString &sourcePath, const QString &destinationPath)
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

// Rewrite only OsmAnd's root appearance extensions, preserving unrelated XML.
bool exportStyledGpx(const QString &sourcePath, const QString &destinationPath,
                     const QVariantMap &appearance, const QVariantMap &split)
{
    QFile source(sourcePath);
    QSaveFile destination(destinationPath);
    if (!source.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly))
        return false;
    const auto osmandNamespace = QStringLiteral("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx");
    QMap<QString, QString> values;
    const auto add = [&](const char *key, const char *name) {
        const auto k = QString::fromLatin1(key);
        if (appearance.contains(k))
            values.insert(QString::fromLatin1(name), appearance.value(k).toString());
    };
    add("color", "color");
    add("width", "width");
    add("lineStyle", "line_style");
    add("linePosition", "line_3d_visualization_position_type");
    add("wallColor", "line_3d_visualization_wall_color_type");
    add("exaggeration", "vertical_exaggeration_scale");
    add("fixedHeight", "elevation_meters");
    add("gradientPalette", "color_palette");
    for (const auto &pair : {qMakePair("showArrows", "show_arrows"),
                             qMakePair("showStartFinish", "show_start_finish")}) {
        const auto key = QString::fromLatin1(pair.first);
        if (appearance.contains(key))
            values.insert(QString::fromLatin1(pair.second), appearance.value(key).toBool()
                          ? QStringLiteral("true") : QStringLiteral("false"));
    }
    if (appearance.contains(QStringLiteral("coloring"))) {
        const auto coloring = appearance.value(QStringLiteral("coloring")).toString();
        values.insert(QStringLiteral("coloring_type"), coloring == QStringLiteral("elevation")
                      ? QStringLiteral("altitude") : coloring.isEmpty() ? QStringLiteral("solid") : coloring);
    }
    if (appearance.contains(QStringLiteral("visualization"))) {
        auto value = appearance.value(QStringLiteral("visualization")).toString();
        const QMap<QString, QString> names{{"speed", "shared_string_speed"},
            {"sensor_speed", "shared_string_speed"}, {"heart_rate", "map_widget_ant_heart_rate"},
            {"cadence", "map_widget_ant_bicycle_cadence"}, {"power", "map_widget_ant_bicycle_power"},
            {"temperature", "shared_string_temperature"}, {"", "none"}};
        values.insert(QStringLiteral("line_3d_visualization_by_type"), names.value(value, value));
    }
    if (!split.isEmpty()) {
        values.insert(QStringLiteral("split_type"), split.value(QStringLiteral("type")).toString());
        values.insert(QStringLiteral("split_interval"), split.value(QStringLiteral("interval")).toString());
    }
    QXmlStreamReader reader(&source);
    QXmlStreamWriter writer(&destination);
    int depth = 0;
    QString gpxNamespace, rootPrefix;
    bool rootExtensions = false, wroteExtensions = false;
    const auto writeValues = [&] {
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            writer.writeStartElement(QStringLiteral("osmlin:") + it.key());
            writer.writeNamespace(osmandNamespace, QStringLiteral("osmlin"));
            writer.writeCharacters(it.value());
            writer.writeEndElement();
        }
    };
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD)
            return false;
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 0) {
                if (reader.name() != u"gpx")
                    return false;
                gpxNamespace = reader.namespaceUri().toString();
                rootPrefix = reader.prefix().toString();
            } else if (depth == 1 && reader.name() == u"extensions" && reader.namespaceUri() == gpxNamespace) {
                if (wroteExtensions)
                    return false;
                wroteExtensions = rootExtensions = true;
            } else if (depth == 2 && rootExtensions && values.contains(reader.name().toString())
                       && (reader.namespaceUri() == osmandNamespace || reader.namespaceUri() == u"https://osmand.net"
                           || reader.namespaceUri() == u"http://osmand.net"
                           || (reader.prefix().isEmpty() && (reader.namespaceUri().isEmpty()
                                                              || reader.namespaceUri() == gpxNamespace)))) {
                reader.skipCurrentElement();
                continue;
            }
            writer.writeStartElement(reader.qualifiedName().toString());
            for (const auto &ns : reader.namespaceDeclarations()) {
                if (ns.prefix().isEmpty())
                    writer.writeDefaultNamespace(ns.namespaceUri().toString());
                else
                    writer.writeNamespace(ns.namespaceUri().toString(), ns.prefix().toString());
            }
            for (const auto &attribute : reader.attributes())
                writer.writeAttribute(attribute.qualifiedName().toString(), attribute.value().toString());
            ++depth;
            continue;
        }
        if (token == QXmlStreamReader::EndElement) {
            if (depth == 2 && rootExtensions) {
                writeValues();
                rootExtensions = false;
            } else if (depth == 1 && !wroteExtensions && !values.isEmpty()) {
                writer.writeStartElement(rootPrefix.isEmpty() ? QStringLiteral("extensions")
                                         : rootPrefix + QStringLiteral(":extensions"));
                writeValues();
                writer.writeEndElement();
            }
            --depth;
        }
        if (token != QXmlStreamReader::Invalid)
            writer.writeCurrentToken(reader);
    }
    return depth == 0 && !reader.hasError() && !writer.hasError() && destination.commit();
}

bool validPathName(const QString &name)
{
    static const QRegularExpression illegal(QStringLiteral(R"([/\\:*?"<>|\p{Cc}])"));
    return !name.isEmpty() && !name.startsWith(u'.') && !name.endsWith(u' ') && !illegal.match(name).hasMatch();
}

QString trackStem(const QString &name)
{
    auto stem = name.trimmed();
    if (stem.endsWith(QStringLiteral(".gpx"), Qt::CaseInsensitive))
        stem.chop(4);
    return validPathName(stem) ? stem : QString();
}

QString parentFolder(const QString &path)
{
    const auto separator = path.lastIndexOf(u'/');
    return separator < 0 ? QString() : path.left(separator);
}

QString childPath(const QString &folder, const QString &name)
{
    return folder.isEmpty() ? name : folder + u'/' + name;
}

quint32 gpxColor(const OsmAnd::GpxExtensions &extensions, quint32 fallback)
{
    const auto value = extensions.getValues().value(QStringLiteral("color")).toString();
    return OsmAnd::Utilities::parseColor(value, OsmAnd::ColorARGB(fallback)).argb;
}

using Gpx = OsmAnd::GpxDocument;
const auto creationDate = QStringLiteral("creation_date");
const auto visitedDate = QStringLiteral("visited_date");
const auto splitTypeKey = QStringLiteral("type");
const auto splitIntervalKey = QStringLiteral("interval");
const auto distanceSplit = QStringLiteral("distance");
const auto timeSplit = QStringLiteral("time");
const auto slopeSplit = QStringLiteral("uphill_downhill");
const auto noSplit = QStringLiteral("no_split");
const auto sortModeKey = QStringLiteral("sortMode");

std::optional<TrackFilter::Options> gpsFilterOptions(const QVariantMap &input)
{
    TrackFilter::Options options;
    bool valid = false;
    const auto smoothing = input.value(QStringLiteral("smoothing"), 0).toDouble(&valid);
    if (!valid || !std::isfinite(smoothing) || smoothing < 0 || smoothing > 100 || std::floor(smoothing) != smoothing)
        return {};
    options.smoothingMeters = int(smoothing);

    const auto getRange = [&input](const QString &key, std::optional<TrackFilter::Range> &range) {
        if (!input.contains(key))
            return true;
        const auto bounds = input.value(key).toList();
        if (bounds.size() != 2)
            return false;
        bool minimumOk = false;
        bool maximumOk = false;
        const double minimum = bounds.at(0).toDouble(&minimumOk);
        const double maximum = bounds.at(1).toDouble(&maximumOk);
        if (!minimumOk || !maximumOk || !std::isfinite(minimum) || !std::isfinite(maximum) || maximum < minimum)
            return false;
        range = TrackFilter::Range{minimum, maximum};
        return true;
    };
    if (!getRange(QStringLiteral("speed"), options.speed)
        || !getRange(QStringLiteral("altitude"), options.altitude)
        || (options.speed && options.speed->minimum < 0))
        return {};

    if (input.contains(QStringLiteral("hdop"))) {
        const double hdop = input.value(QStringLiteral("hdop")).toDouble(&valid);
        if (!valid || !std::isfinite(hdop) || hdop < 0)
            return {};
        options.maximumHdop = hdop;
    }
    return options;
}

QString smartSortKey(Tracks::SortScope scope, const QString &organization, const QString &group)
{
    const auto scopeKey = QString::fromLatin1(QMetaEnum::fromType<Tracks::SortScope>().valueToKey(int(scope)));
    if (group.isEmpty())
        return scopeKey;
    // Include the organizer type; the same key can identify unrelated groups.
    return QString::fromUtf8(QJsonDocument(QJsonArray{scopeKey, organization, group}).toJson(QJsonDocument::Compact));
}

qint64 lastPointTime(const QList<OsmAnd::Ref<Gpx::WptPt>> &points)
{
    for (auto point = points.crbegin(); point != points.crend(); ++point) {
        if ((*point)->timestamp.isValid() && (*point)->timestamp.toMSecsSinceEpoch() > 0)
            return (*point)->timestamp.toMSecsSinceEpoch();
    }
    return 0;
}

qint64 creationTime(const Gpx &document)
{
    if (document.metadata && document.metadata->timestamp.isValid()
        && document.metadata->timestamp.toMSecsSinceEpoch() > 0) {
        return document.metadata->timestamp.toMSecsSinceEpoch();
    }
    for (auto track = document.tracks.crbegin(); track != document.tracks.crend(); ++track) {
        const auto &segments = (*track)->segments;
        for (auto segment = segments.crbegin(); segment != segments.crend(); ++segment) {
            if (const auto time = lastPointTime((*segment)->points); time > 0)
                return time;
        }
    }
    for (auto route = document.routes.crbegin(); route != document.routes.crend(); ++route) {
        if (const auto time = lastPointTime((*route)->points); time > 0)
            return time;
    }
    return lastPointTime(document.points);
}

QVariantMap validatedSplitOptions(const QString &type, double interval)
{
    if (type == noSplit || type == slopeSplit)
        return {{splitTypeKey, type}, {splitIntervalKey, 0}};
    if (!std::isfinite(interval) || interval < 1
        || (type != distanceSplit && (type != timeSplit || std::floor(interval) != interval)))
        return {};
    return {{splitTypeKey, type}, {splitIntervalKey, interval}};
}

struct TrackAnalysis {
    struct Sample {
        QPointF location;
        double distance;
        double elapsed;
        double elevation;
        double speed;
        qint64 edgeSeconds = 0;
        qint64 timestamp = 0;
        qint64 chartMillis = 0;
    };

    struct Statistics {
        double sum = 0;
        double maximum = 0;
        qsizetype count = 0;

        void add(double value)
        {
            sum += value;
            maximum = count ? std::max(maximum, value) : value;
            ++count;
        }

        double mean(double fallback = -1) const { return count ? sum / count : fallback; }
    };

    static constexpr qsizetype intervalRowLimit = 5000;

    QList<QGeoCoordinate> coordinates;
    QList<QList<Sample>> sections;
    QList<Sample> elevationSection;
    double distance = 0;
    double elapsed = 0;
    qint64 chartMillis = 0;
    bool completeChartTimes = true;
    bool chartMissingAtEnd = false;
    bool chartTimeAfterMissing = false;
    bool chartIncludeSectionGaps = false;
    QDateTime previousChartTime;
    qint64 completedSectionMillis = 0;
    double expectedSeconds = 0;
    double minElevation = std::numeric_limits<double>::infinity();
    double maxElevation = -std::numeric_limits<double>::infinity();
    double movingDistance = 0;
    qint64 movingMillis = 0;
    double elevationGain = 0;
    double elevationLoss = 0;
    Statistics elevation, trackSpeed, sensorSpeed, heartRate, cadence, power, temperature, filterTemperature;
    QDateTime firstTime;
    QDateTime lastTime;
    QDateTime firstSectionTime;
    QDateTime lastSectionTime;
    QDateTime previousTime;
    bool collectSamples = false;
    bool hasRecordedSpeed = false;
    bool hasSpeed = false;
    bool hasVehicleMetrics = false;

    void finishElevationSection()
    {
        const auto [gain, loss] = ElevationAnalysis::differences(elevationSection);
        elevationGain += gain;
        elevationLoss += loss;
        elevationSection.clear();
    }

    void startSection()
    {
        finishElevationSection();
        completedSectionMillis += firstSectionTime.msecsTo(lastSectionTime);
        firstSectionTime = {};
        lastSectionTime = {};
        previousTime = {};
        if (collectSamples && (sections.isEmpty() || !sections.last().isEmpty()))
            sections.append(QList<Sample>{});
    }

    void addSensors(const Gpx::WptPt &point)
    {
        if (point.extensions.isEmpty())
            return;
        const auto values = point.getValues();
        const auto read = [&values](const QStringList &names) {
            for (const auto &name : names) {
                for (const auto &key : {name, QStringLiteral("TrackPointExtension:") + name}) {
                    bool ok = false;
                    const double value = values.value(key).toDouble(&ok);
                    if (ok && std::isfinite(value))
                        return value;
                }
            }
            return std::numeric_limits<double>::quiet_NaN();
        };
        const auto addPositive = [](Statistics &statistics, double value) {
            if (value > 0)
                statistics.add(value);
        };
        addPositive(sensorSpeed, read({QStringLiteral("speed_sensor")}));
        addPositive(heartRate, read({QStringLiteral("hr"), QStringLiteral("heartrate")}));
        addPositive(cadence, read({QStringLiteral("cad"), QStringLiteral("cadence")}));
        addPositive(power, read({QStringLiteral("power")}));
        for (const auto *key : {"vm_eload", "vm_tpos", "vm_eotemp", "vm_fpress", "vm_bvol",
                                "vm_atemp", "vm_espeed", "vm_runtime", "vm_vspeed", "vm_itemp",
                                "vm_ctemp", "vm_fcons", "vm_fuel"}) {
            if (read({QString::fromLatin1(key)}) > 0) {
                hasVehicleMetrics = true;
                break;
            }
        }
        const auto air = read({QStringLiteral("atemp")});
        const auto water = read({QStringLiteral("wtemp"), QStringLiteral("temp")});
        const auto value = std::isfinite(air) ? (std::isfinite(water) ? std::max(air, water) : air) : water;
        if (std::isfinite(value)) {
            temperature.add(value);
            // GpxTrackAnalysis aggregates only positive sensor temperatures for filters.
            if (value > 0)
                filterTemperature.add(value);
        }
    }

    void add(const Gpx::WptPt &point, const QPointF &previous)
    {
        const auto &position = point.position;
        coordinates.append({position.latitude, position.longitude});
        double length = 0;
        if (std::isfinite(previous.x())) {
            GeographicLib::Geodesic::WGS84().Inverse(previous.y(), previous.x(),
                                                      position.latitude, position.longitude, length);
            distance += length;
        }
        if (std::isfinite(point.elevation)) {
            minElevation = std::min(minElevation, point.elevation);
            maxElevation = std::max(maxElevation, point.elevation);
            elevation.add(point.elevation);
        }
        if (point.timestamp.isValid()) {
            if (!firstTime.isValid() || point.timestamp < firstTime)
                firstTime = point.timestamp;
            if (!lastTime.isValid() || point.timestamp > lastTime)
                lastTime = point.timestamp;
            if (!firstSectionTime.isValid() || point.timestamp < firstSectionTime)
                firstSectionTime = point.timestamp;
            if (!lastSectionTime.isValid() || point.timestamp > lastSectionTime)
                lastSectionTime = point.timestamp;
        }
        const bool timeSpecified = previousTime.isValid() && point.timestamp.isValid();
        const qint64 intervalMillis = timeSpecified ? std::max(qint64(0), previousTime.msecsTo(point.timestamp)) : 0;
        // Android accumulates nonnegative point deltas from the earliest time.
        // Android stores missing times as zero: a trailing missing point adds
        // max(0, 0 - previousTime), i.e. no elapsed time. A later timed point
        // needs separate handling because its delta is measured from zero.
        if (!point.timestamp.isValid() || point.timestamp.toMSecsSinceEpoch() <= 0) {
            completeChartTimes = false;
            chartMissingAtEnd = true;
        } else if (chartMissingAtEnd) {
            chartTimeAfterMissing = true;
        }
        if (previousTime.isValid())
            chartMillis += intervalMillis;
        else if (chartIncludeSectionGaps && previousChartTime.isValid() && point.timestamp.isValid())
            chartMillis += std::max(qint64(0), previousChartTime.msecsTo(point.timestamp));
        previousChartTime = point.timestamp;
        const double interval = intervalMillis / 1000.0;
        elapsed += interval;
        double speed = qQNaN();
        if (std::isfinite(point.speed) && point.speed > 0) {
            speed = point.speed;
            hasRecordedSpeed = true;
        } else if (!hasRecordedSpeed && interval > 0) {
            speed = length / interval;
        }
        if (std::isfinite(speed) && speed > 0) {
            hasSpeed = true;
            trackSpeed.add(speed);
            if (timeSpecified && length > intervalMillis / 10000.0) {
                movingDistance += length;
                movingMillis += intervalMillis;
            }
        }
        addSensors(point);
        const Sample sample{{position.longitude, position.latitude}, distance, elapsed,
                            point.elevation, speed,
                            timeSpecified ? std::abs(previousTime.msecsTo(point.timestamp) / 1000) : 0,
                            point.timestamp.isValid() ? point.timestamp.toMSecsSinceEpoch() : 0,
                            chartMillis};
        elevationSection.append(sample);
        if (collectSamples)
            sections.last().append(sample);
        previousTime = point.timestamp;
    }

    double duration(bool withoutGaps) const
    {
        const auto milliseconds = withoutGaps
            ? completedSectionMillis + firstSectionTime.msecsTo(lastSectionTime)
            : firstTime.msecsTo(lastTime);
        return milliseconds > 0 ? milliseconds / 1000.0 : expectedSeconds;
    }

    QVariantMap chart() const
    {
        QVariantList elevationSections;
        QVariantList slopeSections;
        QVariantList speedSections;
        bool distinctElevations = false;
        double firstElevationDistance = -1;
        for (const auto &section : sections) {
            for (const auto &sample : section) {
                if (!std::isfinite(sample.elevation))
                    continue;
                if (firstElevationDistance < 0)
                    firstElevationDistance = sample.distance;
                else if (sample.distance > firstElevationDistance)
                    distinctElevations = true;
            }
        }
        const bool generalTimedSlope = sections.size() > 1
            && chartIncludeSectionGaps && firstTime.isValid() && lastTime.isValid()
            && distinctElevations;
        QList<Sample> generalSlopeInput;
        for (const auto &section : sections) {
            QVariantList elevations;
            QVariantList speeds;
            QList<Sample> slopeInput;
            const auto finishElevation = [&] {
                if (!elevations.isEmpty()) {
                    elevationSections.append(QVariant(elevations));
                    elevations.clear();
                }
            };
            const auto finishSlope = [&] {
                // Android's slope x-axis uses the analysis time span even if
                // some individual point timestamps are missing.
                const bool timedSlope = sections.size() == 1
                    && firstTime.isValid() && lastTime.isValid();
                // GPXInterpolator starts at distance zero with the first
                // available elevation even when earlier elevations are absent.
                if (timedSlope && !slopeInput.isEmpty()
                    && section.first().distance < slopeInput.first().distance) {
                    auto first = slopeInput.first();
                    first.distance = section.first().distance;
                    first.location = section.first().location;
                    slopeInput.prepend(first);
                }
                // Android extrapolates the last elevation pair through a
                // trailing elevation gap up to the track's total distance.
                if (timedSlope && slopeInput.size() >= 2
                    && section.last().distance > slopeInput.last().distance) {
                    const auto &a = slopeInput.at(slopeInput.size() - 2);
                    const auto &b = slopeInput.last();
                    auto last = section.last();
                    last.elevation = b.elevation + (b.elevation - a.elevation)
                        * (last.distance - b.distance) / (b.distance - a.distance);
                    slopeInput.append(last);
                }
                if (generalTimedSlope) {
                    for (const auto &sample : slopeInput) {
                        if (!generalSlopeInput.isEmpty() && generalSlopeInput.last().distance == sample.distance)
                            generalSlopeInput.last() = sample;
                        else
                            generalSlopeInput.append(sample);
                    }
                } else {
                    const auto slopes = slopeChart(slopeInput, timedSlope ? firstTime.toMSecsSinceEpoch() : 0,
                                                   timedSlope ? firstTime.msecsTo(lastTime) : 0);
                    if (!slopes.isEmpty())
                        slopeSections.append(QVariant(slopes));
                }
                slopeInput.clear();
            };
            const auto finishSpeed = [&] {
                if (!speeds.isEmpty()) {
                    speedSections.append(QVariant(speeds));
                    speeds.clear();
                }
            };
            for (const auto &sample : section) {
                QVariantMap value{
                    {QStringLiteral("location"), sample.location},
                    {QStringLiteral("distance"), sample.distance},
                    {QStringLiteral("elapsed"), sample.elapsed}};
                if (sample.timestamp > 0)
                    value.insert(QStringLiteral("timestamp"), sample.timestamp);
                // A missing point followed by a timed point has no reliable
                // time coordinate. Break the line there, but resume using
                // only known adjacent deltas rather than Android's epoch delta.
                if ((completeChartTimes || (sections.size() == 1 && !chartTimeAfterMissing)
                     || (sample.timestamp > 0 && (chartTimeAfterMissing || sections.size() > 1)))
                    && (sections.size() == 1 || chartIncludeSectionGaps) && firstTime.isValid())
                    value.insert(QStringLiteral("timestamp"), firstTime.toMSecsSinceEpoch() + sample.chartMillis);
                if (std::isfinite(sample.elevation)) {
                    value.insert(QStringLiteral("value"), sample.elevation);
                    elevations.append(value);
                    if (slopeInput.isEmpty() || slopeInput.last().distance != sample.distance)
                        slopeInput.append(sample);
                } else {
                    finishElevation();
                }
                if (std::isfinite(sample.speed)) {
                    value.insert(QStringLiteral("value"), sample.speed);
                    speeds.append(value);
                } else {
                    finishSpeed();
                }
            }
            finishElevation();
            finishSlope();
            finishSpeed();
        }
        if (generalTimedSlope) {
            if (generalSlopeInput.first().distance > sections.first().first().distance) {
                auto first = generalSlopeInput.first();
                first.distance = sections.first().first().distance;
                first.location = sections.first().first().location;
                generalSlopeInput.prepend(first);
            }
            if (generalSlopeInput.last().distance < sections.last().last().distance) {
                const auto &a = generalSlopeInput.at(generalSlopeInput.size() - 2);
                const auto &b = generalSlopeInput.last();
                auto last = sections.last().last();
                last.elevation = b.elevation + (b.elevation - a.elevation)
                    * (last.distance - b.distance) / (b.distance - a.distance);
                generalSlopeInput.append(last);
            }
            const auto slopes = slopeChart(generalSlopeInput, firstTime.toMSecsSinceEpoch(),
                                           firstTime.msecsTo(lastTime));
            if (!slopes.isEmpty())
                slopeSections.append(QVariant(slopes));
        }
        return {
            {QStringLiteral("distance"), distance},
            {QStringLiteral("elapsed"), elapsed},
            {QStringLiteral("slopeTimeSpan"), firstTime.isValid() && lastTime.isValid()
                 ? firstTime.msecsTo(lastTime) / 1000.0 : 0},
            {QStringLiteral("startTimestamp"), firstTime.isValid() ? firstTime.toMSecsSinceEpoch() : 0},
            {QStringLiteral("endTimestamp"), (completeChartTimes || sections.size() == 1 || chartTimeAfterMissing || chartIncludeSectionGaps)
                 && (sections.size() == 1 || chartIncludeSectionGaps) && firstTime.isValid()
                 ? firstTime.toMSecsSinceEpoch() + chartMillis : lastTime.isValid() ? lastTime.toMSecsSinceEpoch() : 0},
            {QStringLiteral("elevation"), elevationSections},
            {QStringLiteral("slope"), slopeSections},
            {QStringLiteral("speed"), hasSpeed ? speedSections : QVariantList{}}};
    }

    QVariantMap intervals(double interval, bool byDistance) const
    {
        QVariantList rows;
        bool truncated = false;
        for (const auto &section : sections) {
            if (section.size() < 2)
                continue;
            const auto &first = section.first();
            QPointF start = first.location;
            double distance = 0;
            double elapsed = 0;
            double startDistance = 0;
            double startTime = 0;
            double boundary = interval;
            const auto append = [&](const QPointF &end, double endDistance, double endTime) {
                if (rows.size() == intervalRowLimit) {
                    truncated = true;
                    return;
                }
                rows.append(QVariantMap{
                    {QStringLiteral("start"), start},
                    {QStringLiteral("end"), end},
                    {QStringLiteral("distance"), endDistance - startDistance},
                    {QStringLiteral("time"), endTime - startTime}});
                start = end;
                startDistance = endDistance;
                startTime = endTime;
            };

            for (qsizetype i = 1; i < section.size() && !truncated; ++i) {
                const auto &a = section.at(i - 1);
                const auto &b = section.at(i);
                const double edgeDistance = b.distance - a.distance;
                const double metric = byDistance ? distance : elapsed;
                const double edgeMetric = byDistance ? edgeDistance : b.edgeSeconds;
                // SplitMetric carries fractions forward, including multiple boundaries on a single edge.
                while (metric + edgeMetric > boundary && !truncated) {
                    const double fraction = (boundary - metric) / edgeMetric;
                    const double longitude = std::remainder(b.location.x() - a.location.x(), 360);
                    const QPointF location(std::remainder(a.location.x() + fraction * longitude, 360),
                                           a.location.y() + fraction * (b.location.y() - a.location.y()));
                    append(location, distance + fraction * edgeDistance, elapsed + fraction * b.edgeSeconds);
                    boundary += interval;
                }
                distance += edgeDistance;
                elapsed += b.edgeSeconds;
            }
            if (!truncated)
                append(section.last().location, distance, elapsed);
            if (truncated)
                break;
        }
        return {{QStringLiteral("rows"), rows}, {QStringLiteral("truncated"), truncated}};
    }

    static QList<qsizetype> elevationExtrema(const QList<Sample> &section)
    {
        return ElevationAnalysis::extrema(section);
    }

    QVariantMap slopeIntervals() const
    {
        enum Slope { Downhill, Flat, Uphill };
        static const QString labels[]{Tracks::tr("Downhill"), Tracks::tr("Flat"), Tracks::tr("Uphill")};
        QVariantList rows;
        bool truncated = false;
        for (const auto &section : sections) {
            const auto extrema = elevationExtrema(section);
            if (extrema.size() < 2)
                continue;
            const auto classify = [&section](qsizetype first, qsizetype last) {
                const double change = section.at(last).elevation - section.at(first).elevation;
                return std::abs(change) < 1 ? Flat : change > 0 ? Uphill : Downhill;
            };
            const auto append = [&](qsizetype first, qsizetype last, Slope slope, int number) {
                const auto &start = section.at(first);
                const auto &end = section.at(last);
                const double length = end.distance - start.distance;
                rows.append(QVariantMap{
                    {QStringLiteral("title"), Tracks::tr("%1 %2").arg(labels[slope]).arg(number)},
                    {QStringLiteral("start"), start.location},
                    {QStringLiteral("end"), end.location},
                    {QStringLiteral("distance"), length},
                    {QStringLiteral("time"), end.elapsed - start.elapsed},
                    {QStringLiteral("grade"), length > 0 ? 100 * (end.elevation - start.elevation) / length : 0}});
            };
            int counts[3]{};
            auto first = extrema.first();
            auto last = extrema.at(1);
            auto slope = classify(first, last);
            for (qsizetype i = 2; i < extrema.size(); ++i) {
                const auto next = extrema.at(i);
                const auto nextSlope = classify(last, next);
                if (slope != nextSlope) {
                    if (rows.size() == intervalRowLimit)
                        break;
                    append(first, last, slope, ++counts[slope]);
                    first = last;
                    slope = nextSlope;
                }
                last = next;
            }
            if (rows.size() == intervalRowLimit) {
                truncated = true;
                break;
            }
            append(first, last, slope, ++counts[slope]);
        }
        return {{QStringLiteral("rows"), rows}, {QStringLiteral("truncated"), truncated}};
    }

    static QVariantList slopeChart(const QList<Sample> &input, qint64 origin, qint64 span)
    {
        if (input.size() < 2)
            return {};
        const double start = input.first().distance;
        const double extent = input.last().distance - start;
        // ChartUtils interpolates every five meters and differentiates using a 20 m window.
        // Bound the number of interpolated samples on long GPX files.
        const double step = std::max(5.0, extent / 10000);
        const int count = int(extent / step) + 1;
        if (count < 5)
            return {};

        QList<double> elevations;
        QList<double> times;
        QList<qint64> timestamps;
        QList<const Sample *> nearest;
        elevations.reserve(count);
        times.reserve(count);
        timestamps.reserve(count);
        nearest.reserve(count);
        qsizetype right = 1;
        for (int index = 0; index < count; ++index) {
            const double distance = start + step * index;
            while (right + 1 < input.size() && input.at(right).distance < distance)
                ++right;
            const auto &a = input.at(right - 1);
            const auto &b = input.at(right);
            const double fraction = (distance - a.distance) / (b.distance - a.distance);
            elevations.append(a.elevation + (b.elevation - a.elevation) * fraction);
            times.append(a.elapsed + (b.elapsed - a.elapsed) * fraction);
            // A missing or decreasing clock cannot support interpolation, but
            // an exact endpoint still has its own known time.
            timestamps.append(fraction == 0 ? a.timestamp
                              : fraction == 1 ? b.timestamp
                              : a.timestamp > 0 && b.timestamp >= a.timestamp
                                    ? a.timestamp + qint64((b.timestamp - a.timestamp) * fraction) : 0);
            nearest.append(fraction < 0.5 ? &a : &b);
        }

        QVariantList result;
        result.reserve(count);
        for (int index = 0; index < count; ++index) {
            const double h = elevations.at(index);
            double rise = 0;
            if (index < 2)
                rise = -1.5 * h + 2 * elevations.at(index + 1) - 0.5 * elevations.at(index + 2);
            else if (index >= count - 2)
                rise = 0.5 * elevations.at(index - 2) - 2 * elevations.at(index - 1) + 1.5 * h;
            else
                rise = (elevations.at(index + 2) - elevations.at(index - 2)) / 4;
            QVariantMap sample{
                {QStringLiteral("location"), nearest.at(index)->location},
                {QStringLiteral("distance"), start + step * index},
                {QStringLiteral("elapsed"), origin > 0 ? double(span) * index / count / 1000.0 : times.at(index)},
                {QStringLiteral("value"), 100 * rise / step}};
            if (origin > 0)
                sample.insert(QStringLiteral("timestamp"), origin + qint64(double(span) * index / count));
            else if (timestamps.at(index) > 0)
                sample.insert(QStringLiteral("timestamp"), timestamps.at(index));
            result.append(sample);
        }
        return result;
    }
};

void appendSegments(QList<Tracks::Segment> &segments, TrackAnalysis &analysis,
                    const QList<OsmAnd::Ref<Gpx::WptPt>> &points, quint32 color, const QString &width)
{
    QList<QPointF> path;
    QList<double> speeds;
    QList<double> elevations;
    QMap<QString, QList<double>> sensorValues;
    QList<int> originalIndices;
    QList<int> originalFirstIndices;
    analysis.startSection();
    for (qsizetype pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
        const auto &point = points.at(pointIndex);
        const auto &position = point->position;
        if (!(std::abs(position.longitude) <= 180 && std::abs(position.latitude) <= 90)) {
            if (path.size() > 1) {
                segments.append({path, color, width, speeds, {}, elevations, sensorValues});
                segments.last().originalIndices = originalIndices;
                segments.last().originalFirstIndices = originalFirstIndices;
            }
            path.clear();
            speeds.clear();
            elevations.clear();
            sensorValues.clear();
            originalIndices.clear();
            originalFirstIndices.clear();
            analysis.startSection();
            continue;
        }
        const QPointF coordinate(position.longitude, position.latitude);
        const auto previous = path.isEmpty() ? QPointF(qQNaN(), qQNaN()) : path.last();
        analysis.add(*point, previous);
        if (path.isEmpty() || path.last() != coordinate) {
            path.append(coordinate);
            originalIndices.append(int(pointIndex));
            originalFirstIndices.append(int(pointIndex));
            speeds.append(analysis.elevationSection.last().speed);
            elevations.append(point->elevation);
            const auto values = point->getValues();
            const auto read = [&values](const QStringList &names) {
                for (const auto &name : names) {
                    for (const auto &key : {name, QStringLiteral("TrackPointExtension:") + name}) {
                        bool ok = false;
                        const auto value = values.value(key).toDouble(&ok);
                        if (ok && std::isfinite(value))
                            return value;
                    }
                }
                return 0.0;
            };
            sensorValues["heart_rate"].append(read({"hr", "heartrate"}));
            sensorValues["cadence"].append(read({"cad", "cadence"}));
            sensorValues["power"].append(read({"power"}));
            sensorValues["temperature"].append(read({"atemp", "wtemp", "temp"}) + 100);
            sensorValues["sensor_speed"].append(read({"speed_sensor"}) * 10);
        } else
            originalIndices.last() = int(pointIndex);
    }
    if (path.size() > 1) {
        segments.append({path, color, width, speeds, {}, elevations, sensorValues});
        segments.last().originalIndices = originalIndices;
        segments.last().originalFirstIndices = originalFirstIndices;
    }
}
}

Tracks::Tracks(const QString &directory, QObject *parent)
    : QAbstractListModel(parent), m_directory(directory),
      m_smartFolders(QDir(directory).filePath(QStringLiteral("smart-folders.json")))
{
    const QDir folder(directory);
    connect(this, &Tracks::tracksRelocated, this, [this](const QMap<QString, QString> &paths) {
        QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
        auto backup = selection.value(QStringLiteral("quickActionBackup")).toStringList();
        for (auto &file : backup)
            file = paths.value(file, file);
        if (selection.contains(QStringLiteral("quickActionBackup")))
            selection.setValue(QStringLiteral("quickActionBackup"), backup);
    });
    connect(this, &Tracks::trackRemoved, this, [this](const QString &file) {
        QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
        auto backup = selection.value(QStringLiteral("quickActionBackup")).toStringList();
        if (backup.removeAll(file))
            selection.setValue(QStringLiteral("quickActionBackup"), backup);
    });
    const QSettings selection(folder.filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    bool validMode = false;
    const auto sortKey = selection.value(sortModeKey).toByteArray();
    const int mode = QMetaEnum::fromType<SortMode>().keyToValue(sortKey.constData(), &validMode);
    if (validMode && isSortModeAllowed(SortMode(mode), SortScope::Tracks))
        m_sortMode = SortMode(mode);
    const auto folderModes = selection.value(QStringLiteral("folderSortModes")).toMap();
    for (auto it = folderModes.cbegin(); it != folderModes.cend(); ++it) {
        const auto key = it.value().toByteArray();
        const int value = QMetaEnum::fromType<SortMode>().keyToValue(key.constData(), &validMode);
        if (validMode && isSortModeAllowed(SortMode(value), SortScope::Tracks))
            m_folderSortModes.insert(it.key(), SortMode(value));
    }
    const auto hidden = selection.value(QStringLiteral("hidden")).toStringList();
    const auto appearance = selection.value(QStringLiteral("appearance")).toMap();
    const auto splits = selection.value(QStringLiteral("splits")).toMap();
    const auto gpsFilters = selection.value(QStringLiteral("gpsFilters")).toMap();
    const auto joined = selection.value(QStringLiteral("joinedSegments")).toStringList();
    QStringList directories{QString()};
    if (!QFileInfo(folder.absolutePath()).isSymLink()) {
        for (qsizetype index = 0; index < directories.size(); ++index) {
            const auto relative = directories.at(index);
            const QDir current(folder.filePath(relative));
            for (const auto &name : current.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (validPathName(name))
                    directories.append(childPath(relative, name));
            }
            for (const auto &name : current.entryList({QStringLiteral("*.gpx")}, QDir::Files | QDir::NoSymLinks,
                                                       QDir::Name)) {
                const auto file = childPath(relative, name);
                auto track = load(folder.filePath(file), nullptr, nullptr, nullptr, joined.contains(file));
                if (!hasContent(track))
                    continue;
                track.file = file;
                track.shown = !hidden.contains(file);
                const auto overrides = appearance.value(file).toMap();
                for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
                    track.appearance.insert(it.key(), it.value());
                const auto options = splits.value(file).toMap();
                track.splitOverride = validatedSplitOptions(options.value(splitTypeKey).toString(),
                                                           options.value(splitIntervalKey).toDouble());
                const auto filter = gpsFilters.value(file).toMap();
                if (filter.isEmpty() || gpsFilterOptions(filter))
                    track.gpsFilter = filter;
                m_tracks.append(std::move(track));
            }
        }
    }
    m_folders = directories.mid(1);
    connect(&m_cityWorker, &QFutureWatcherBase::finished, this, [this] {
        const bool current = !m_cityQuery->isAborted();
        m_cityQuery.reset();
        if (current) {
            m_nearestCities.insert(m_cityWorker.result());
            emit nearestCitiesChanged();
        }
        resolveNearestCities();
    });
    connect(this, &Tracks::rowsInserted, this, &Tracks::resolveNearestCities);
    connect(this, &Tracks::modelReset, this, &Tracks::resolveNearestCities);
    connect(this, &Tracks::dataChanged, this, &Tracks::resolveNearestCities);
    connect(this, &Tracks::dataChanged, this, &Tracks::refreshFilteredDisplay);
    connect(this, &Tracks::rowsInserted, this, &Tracks::refreshFilteredDisplay);
    connect(this, &Tracks::rowsRemoved, this, &Tracks::refreshFilteredDisplay);
    connect(this, &Tracks::tracksRelocated, this, &Tracks::refreshFilteredDisplay);
    connect(this, &Tracks::visibilityChanged, this, [this] {
        if (!m_publishingFilter)
            refreshFilteredDisplay();
    });
    connect(&m_slopeWorker, &QFutureWatcherBase::finished, this, [this] {
        m_slopeRunning = false;
        if (m_slopeWorkerGeneration == m_slopeGeneration && m_slopeCancel
            && !m_slopeCancel->load(std::memory_order_relaxed)) {
            m_slopeSeries = m_slopeWorker.result();
            m_publishingFilter = true;
            emit visibilityChanged();
            m_publishingFilter = false;
        } else {
            startSlopeDisplay();
        }
    });
    refreshFilteredDisplay();
}

QVariantMap Tracks::routeChart(const OsmAnd::GpxDocument *document)
{
    if (!document)
        return {};
    TrackAnalysis analysis;
    analysis.collectSamples = true;
    QList<Segment> segments;
    for (const auto &track : document->tracks) {
        for (const auto &segment : track->segments)
            appendSegments(segments, analysis, segment->points, 0, {});
    }
    auto chart = analysis.chart();
    if (chart.value(QStringLiteral("elevation")).toList().isEmpty())
        return {};
    chart.insert(QStringLiteral("speed"), QVariantList{});
    chart.insert(QStringLiteral("elapsed"), 0);
    return chart;
}

Tracks::~Tracks()
{
    if (m_slopeCancel)
        m_slopeCancel->store(true, std::memory_order_relaxed);
    if (m_cityQuery)
        m_cityQuery->abort();
    m_cityWorker.waitForFinished();
}

void Tracks::setMapCollection(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    if (m_mapCollection == collection)
        return;
    if (m_cityQuery)
        m_cityQuery->abort();
    m_mapCollection = collection;
    if (!m_nearestCities.isEmpty()) {
        m_nearestCities.clear();
        emit nearestCitiesChanged();
    }
    resolveNearestCities();
}

void Tracks::requestNearestCities()
{
    m_nearestCitiesRequested = true;
    resolveNearestCities();
}

void Tracks::resolveNearestCities()
{
    if (!m_nearestCitiesRequested || !m_mapCollection || m_cityQuery)
        return;
    QSet<QGeoCoordinate> missing;
    for (const auto &track : m_tracks) {
        if (track.analysisStart.isValid() && !m_nearestCities.contains(track.analysisStart))
            missing.insert(track.analysisStart);
    }
    if (missing.isEmpty())
        return;
    m_cityQuery = std::make_shared<OsmAnd::SimpleQueryController>();
    m_cityWorker.setFuture(QtConcurrent::run(TrackOrganization::nearestCities, m_mapCollection,
                                              std::move(missing), m_cityQuery));
}

int Tracks::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_tracks.size();
}

QVariant Tracks::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::DoNotUseParent))
        return {};
    const auto &track = m_tracks.at(index.row());
    switch (role) {
    case Name: return track.name;
    case Shown: return track.shown;
    case Start: return track.start;
    case FileName: return track.file;
    case Modified: return track.modified;
    case Created: return track.created > 0 ? track.created : track.modified;
    case Distance: return track.overview.value(QStringLiteral("distance"));
    case Duration: return track.overview.value(QStringLiteral("duration"));
    default: return {};
    }
}

QHash<int, QByteArray> Tracks::roleNames() const
{
    return {{Name, "name"}, {Shown, "shown"}, {Start, "start"}, {FileName, "fileName"}};
}

QString Tracks::error() const
{
    return m_error;
}

bool Tracks::setSortMode(SortMode mode)
{
    if (!isSortModeAllowed(mode, SortScope::Tracks))
        return false;
    if (mode == m_sortMode) {
        setError({});
        return true;
    }
    if (!QDir().mkpath(m_directory)) {
        setError(tr("Could not save track settings."));
        return false;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const auto key = QMetaEnum::fromType<SortMode>().valueToKey(mode);
    selection.setValue(sortModeKey, QString::fromLatin1(key));
    selection.sync();
    if (selection.status() != QSettings::NoError) {
        setError(tr("Could not save track settings."));
        return false;
    }
    m_sortMode = mode;
    setError({});
    emit sortModeChanged();
    return true;
}

Tracks::SortMode Tracks::folderSortMode(const QString &folder) const
{
    return folder.isEmpty() ? sortMode() : m_folderSortModes.value(folder, defaultSortMode(folder, SortScope::Tracks));
}

bool Tracks::setFolderSortMode(const QString &folder, SortMode mode)
{
    if (folder.isEmpty())
        return setSortMode(mode);
    if (folderPath(folder).isEmpty() || !isSortModeAllowed(mode, SortScope::Tracks)) {
        setError(tr("Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_folderSortModes;
    m_folderSortModes.insert(folder, mode);
    saveSettings();
    if (!m_error.isEmpty()) {
        m_folderSortModes = saved;
        return false;
    }
    emit sortModeChanged();
    return true;
}

bool Tracks::setSubfolderSortMode(const QString &folder, SortMode mode)
{
    if (!isSortModeAllowed(mode, SortScope::Tracks) || (!folder.isEmpty() && folderPath(folder).isEmpty())) {
        setError(tr("Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_folderSortModes;
    for (const auto &child : std::as_const(m_folders)) {
        if (folder.isEmpty() || child.startsWith(folder + u'/'))
            m_folderSortModes.insert(child, mode);
    }
    saveSettings();
    if (!m_error.isEmpty()) {
        m_folderSortModes = saved;
        return false;
    }
    emit sortModeChanged();
    return true;
}

bool Tracks::isSortModeAllowed(SortMode mode, SortScope scope)
{
    switch (scope) {
    case SortScope::Tracks:
        return mode >= Nearest && mode <= DurationAscending;
    case SortScope::OrganizedByName:
        return mode == NameAscending || mode == NameDescending;
    case SortScope::OrganizedByValue:
        return mode == ValueAscending || mode == ValueDescending;
    }
    return false;
}

Tracks::SortMode Tracks::defaultSortMode(const QString &folder, SortScope scope)
{
    if (scope == SortScope::OrganizedByValue)
        return ValueAscending;
    if (scope == SortScope::Tracks && (folder.isEmpty() || folder == u"rec" || folder == u"import"))
        return LastModified;
    return NameAscending;
}

Tracks::SortMode Tracks::smartSortMode(const QString &folder, SortScope scope, const QString &organization,
                                      const QString &group) const
{
    const auto key = smartSortKey(scope, organization, group);
    const auto saved = m_smartFolders.sortMode(folder, key).toLatin1();
    bool valid = false;
    const int mode = QMetaEnum::fromType<SortMode>().keyToValue(saved.constData(), &valid);
    return valid && isSortModeAllowed(SortMode(mode), scope) ? SortMode(mode) : defaultSortMode(folder, scope);
}

bool Tracks::setSmartSortMode(const QString &folder, SortScope scope, const QString &organization,
                             const QString &group, SortMode mode)
{
    if (!isSortModeAllowed(mode, scope)) {
        setError(tr("Choose a sort order available for this folder."));
        return false;
    }
    const auto key = smartSortKey(scope, organization, group);
    const auto modeKey = QString::fromLatin1(QMetaEnum::fromType<SortMode>().valueToKey(mode));
    if (!m_smartFolders.setSortMode(folder, key, modeKey)) {
        setError(m_smartFolders.error());
        return false;
    }
    setError({});
    emit sortModeChanged();
    return true;
}

QStringList Tracks::folders() const
{
    auto sorted = m_folders;
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

int Tracks::countInFolder(const QString &folder) const
{
    const auto prefix = folder + u'/';
    return folder.isEmpty() ? rowCount() : std::count_if(m_tracks.cbegin(), m_tracks.cend(), [&prefix](const Track &track) {
        return track.file.startsWith(prefix);
    });
}

QStringList Tracks::filesInFolders(const QStringList &folders) const
{
    QStringList prefixes;
    for (const auto &folder : folders)
        prefixes.append(folder.isEmpty() ? QString() : folder + u'/');

    QStringList files;
    for (const auto &track : m_tracks) {
        const auto includesTrack = [&track](const QString &prefix) {
            return prefix.isEmpty() || track.file.startsWith(prefix);
        };
        if (std::any_of(prefixes.cbegin(), prefixes.cend(), includesTrack))
            files.append(track.file);
    }
    return files;
}

QString Tracks::folderPath(const QString &folder) const
{
    QDir current(m_directory);
    if (QFileInfo(current.absolutePath()).isSymLink())
        return {};
    if (!folder.isEmpty()) {
        for (const auto &name : folder.split(u'/')) {
            const QFileInfo child(current.filePath(name));
            if (!validPathName(name) || child.isSymLink() || !child.isDir() || !current.cd(name))
                return {};
        }
    }
    return current.absolutePath();
}

QString Tracks::managedFilePath(const QString &fileName) const
{
    const auto parent = folderPath(parentFolder(fileName));
    if (parent.isEmpty() || fileName.isEmpty())
        return {};
    const QFileInfo file(QDir(parent).filePath(QFileInfo(fileName).fileName()));
    return file.isFile() && !file.isSymLink() ? file.absoluteFilePath() : QString();
}

bool Tracks::createFolder(const QString &parent, const QString &name)
{
    const auto path = folderPath(parent);
    const auto trimmed = name.trimmed();
    if (path.isEmpty() || !validPathName(trimmed)) {
        setError(tr("Enter a valid track folder name."));
        return false;
    }
    if (!QDir().mkpath(path) || !QDir(path).mkdir(trimmed)) {
        setError(tr("Could not create the folder. The name may already be in use."));
        return false;
    }
    m_folders.append(childPath(parent, trimmed));
    setError({});
    emit foldersChanged();
    return true;
}

bool Tracks::ensureFolder(const QString &folder, QStringList &created)
{
    if (folder.isEmpty())
        return true;
    const auto parts = folder.split(u'/');
    if (std::any_of(parts.cbegin(), parts.cend(), [](const QString &name) { return !validPathName(name); })) {
        setError(tr("The backup contains an invalid track folder name."));
        return false;
    }
    QString parent;
    for (const auto &name : parts) {
        const auto child = childPath(parent, name);
        if (folderPath(child).isEmpty()) {
            const auto path = folderPath(parent);
            if (path.isEmpty() || !QDir().mkpath(path) || !QDir(path).mkdir(name)) {
                setError(tr("Could not create the backup's track folder."));
                return false;
            }
            m_folders.append(child);
            created.append(child);
            emit foldersChanged();
        }
        parent = child;
    }
    return true;
}

bool Tracks::removeEmptyFolder(const QString &folder)
{
    if (folder.isEmpty() || folderPath(folder).isEmpty() || !QDir(m_directory).rmdir(folder))
        return false;
    m_folders.removeAll(folder);
    emit foldersChanged();
    return true;
}

bool Tracks::renameFolder(const QString &folder, const QString &name)
{
    return relocateFolder(folder, parentFolder(folder), name.trimmed());
}

bool Tracks::moveFolder(const QString &folder, const QString &destination)
{
    return relocateFolder(folder, destination, folder.section(u'/', -1));
}

bool Tracks::relocateFolder(const QString &folder, const QString &parent, const QString &name)
{
    const auto path = folderPath(folder);
    const auto parentPath = folderPath(parent);
    const auto oldPrefix = folder + u'/';
    if (folder.isEmpty() || path.isEmpty() || parentPath.isEmpty() || !validPathName(name)
        || parent == folder || parent.startsWith(oldPrefix)) {
        setError(tr("Choose a valid name and a destination outside this folder."));
        return false;
    }
    const auto replacement = childPath(parent, name);
    if (replacement == folder) {
        setError({});
        return true;
    }
    const auto targetPath = QDir(parentPath).filePath(name);
    if (!renameWithoutReplacement(path, targetPath)) {
        setError(tr("Could not move the folder. The destination name may already be in use."));
        return false;
    }

    const auto previousModes = m_folderSortModes;
    const auto newPrefix = replacement + u'/';
    const auto relocate = [&](const QString &entry) {
        return entry == folder ? replacement : newPrefix + entry.mid(oldPrefix.size());
    };
    for (auto &entry : m_folders) {
        if (entry == folder || entry.startsWith(oldPrefix))
            entry = relocate(entry);
    }
    for (const auto &entry : m_folderSortModes.keys()) {
        if (entry == folder || entry.startsWith(oldPrefix))
            m_folderSortModes.insert(relocate(entry), m_folderSortModes.take(entry));
    }
    QMap<QString, QString> renamed;
    for (auto &track : m_tracks) {
        if (track.file.startsWith(oldPrefix)) {
            const auto oldFile = std::exchange(track.file, relocate(track.file));
            renamed.insert(oldFile, track.file);
        }
    }
    saveSettings();
    if (!m_error.isEmpty() && renameWithoutReplacement(targetPath, path)) {
        for (auto &entry : m_folders) {
            if (entry == replacement || entry.startsWith(newPrefix))
                entry = folder + entry.mid(replacement.size());
        }
        m_folderSortModes = previousModes;
        for (auto &track : m_tracks) {
            if (track.file.startsWith(newPrefix))
                track.file = oldPrefix + track.file.mid(newPrefix.size());
        }
        return false;
    }
    if (!m_error.isEmpty()) {
        // The folder is already at its new location; report the partial failure
        // while notifying observers of the actual filesystem state below.
        if (!renamed.isEmpty()) {
            emit tracksRelocated(renamed);
            emit dataChanged(index(0), index(rowCount() - 1), {FileName});
        }
        emit foldersChanged();
        emit sortModeChanged();
        return false;
    }
    if (!renamed.isEmpty()) {
        emit tracksRelocated(renamed);
        emit dataChanged(index(0), index(rowCount() - 1), {FileName});
    }
    emit foldersChanged();
    emit sortModeChanged();
    return true;
}

bool Tracks::removeFolder(const QString &folder)
{
    const auto path = folderPath(folder);
    if (folder.isEmpty() || path.isEmpty()) {
        setError(tr("Choose an existing track folder."));
        return false;
    }
    const bool removed = QDir(path).removeRecursively();
    const auto prefix = folder + u'/';
    bool tracksRemoved = false;
    for (int row = rowCount() - 1; row >= 0; --row) {
        const auto &file = m_tracks.at(row).file;
        if (file.startsWith(prefix) && managedFilePath(file).isEmpty()) {
            removeEntry(row);
            tracksRemoved = true;
        }
    }
    m_folders.removeIf([&](const QString &entry) {
        if ((entry == folder || entry.startsWith(prefix)) && folderPath(entry).isEmpty()) {
            m_folderSortModes.remove(entry);
            return true;
        }
        return false;
    });
    saveSettings();
    const bool settingsSaved = m_error.isEmpty();
    if (!removed)
        setError(tr("Some files could not be deleted from the track folder."));
    if (tracksRemoved)
        emit visibilityChanged();
    emit foldersChanged();
    return removed && settingsSaved;
}

using TrackPaletteStops = QList<QPair<double, QColor>>;

struct TrackPalette
{
    TrackPaletteStops stops;
    QRgb missingColor = 0xffc8c8c8;
};

static QString trackPalettePrefix(const QString &coloring)
{
    if (coloring == u"speed")
        return QStringLiteral("route_speed_");
    if (coloring == u"elevation")
        return QStringLiteral("route_elevation_");
    if (coloring == u"slope")
        return QStringLiteral("route_slope_");
    return {};
}

enum class TrackPaletteRange { Relative, FixedSlope, RelativeSlope };
static const auto relativeSlopePrefix = QStringLiteral("route_relative_slope_");

static TrackPalette readTrackPalette(const QString &path, TrackPaletteRange range);

static QRgb interpolateTrackColor(const TrackPaletteStops &stops, double value)
{
    const auto upper = std::lower_bound(stops.cbegin(), stops.cend(), value,
        [](const auto &entry, double x) { return entry.first < x; });
    if (upper == stops.cbegin())
        return upper->second.rgba();
    if (upper == stops.cend())
        return stops.last().second.rgba();
    const auto lower = upper - 1;
    const double t = (value - lower->first) / (upper->first - lower->first);
    const auto a = lower->second, b = upper->second;
    return QColor(int(a.red() + t * (b.red() - a.red())),
                  int(a.green() + t * (b.green() - a.green())),
                  int(a.blue() + t * (b.blue() - a.blue())),
                  int(a.alpha() + t * (b.alpha() - a.alpha()))).rgba();
}

// Resolve each component relative to an open directory, never following symlinks.
static int openManagedFilterSource(const QString &directory, const QString &name)
{
    if (directory.isEmpty())
        return -1;
    const auto parts = name.split(u'/');
    if (parts.isEmpty() || std::any_of(parts.cbegin(), parts.cend(),
                                       [](const QString &part) { return !validPathName(part); }))
        return -1;
    const auto absolute = QDir(directory).absolutePath();
    int parent = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
        return -1;
    for (const auto &part : absolute.split(u'/', Qt::SkipEmptyParts)) {
        const int next = ::openat(parent, QFile::encodeName(part).constData(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        ::close(parent);
        if (next < 0)
            return -1;
        parent = next;
    }
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const bool last = i == parts.size() - 1;
        const int fd = ::openat(parent, QFile::encodeName(parts.at(i)).constData(),
                                O_RDONLY | O_CLOEXEC | O_NOFOLLOW | (last ? O_NONBLOCK : O_DIRECTORY));
        ::close(parent);
        if (fd < 0)
            return -1;
        parent = fd;
    }
    struct stat status {};
    if (::fstat(parent, &status) != 0 || !S_ISREG(status.st_mode)) {
        ::close(parent);
        return -1;
    }
    return parent;
}

static QByteArray filterSourceIdentity(int fd)
{
    struct stat s {};
    if (fd < 0 || ::fstat(fd, &s) != 0 || !S_ISREG(s.st_mode))
        return {};
    return QByteArray::number(s.st_dev) + ':' + QByteArray::number(s.st_ino) + ':'
        + QByteArray::number(s.st_size) + ':' + QByteArray::number(s.st_mtim.tv_sec) + ':'
        + QByteArray::number(s.st_mtim.tv_nsec) + ':' + QByteArray::number(s.st_ctim.tv_sec)
        + ':' + QByteArray::number(s.st_ctim.tv_nsec);
}

static std::shared_ptr<Gpx> loadManagedFilterSource(const QString &directory, const QString &name,
                                                     QByteArray &identity)
{
    const int parent = openManagedFilterSource(directory, name);
    if (parent < 0)
        return {};
    identity = filterSourceIdentity(parent);
    QFile input;
    if (!input.open(parent, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(parent);
        return {};
    }
    const auto source = Gpx::loadFrom(input);
    if (filterSourceIdentity(input.handle()) != identity)
        return {};
    return source;
}

void Tracks::refreshFilteredDisplay()
{
    ++m_filterGeneration;
    const bool hadFilteredSegments = !m_filteredSegments.isEmpty();
    m_filteredSegments.clear();
    refreshSlopeDisplay();
    if (hadFilteredSegments) {
        m_publishingFilter = true;
        emit visibilityChanged();
        m_publishingFilter = false;
    }
    if (!m_filterRunning)
        startFilteredDisplay();
}

void Tracks::startFilteredDisplay()
{
    struct Request { QString file; QVariantMap options; bool joined; };
    QList<Request> requests;
    for (const auto &track : m_tracks)
        if (track.shown && !track.gpsFilter.isEmpty())
            requests.append({track.file, track.gpsFilter, track.joinSegments});
    if (requests.isEmpty())
        return;

    const auto generation = m_filterGeneration;
    m_filterRunning = true;
    // The configured data directory may itself contain legitimate symlinks.
    // Pin its canonical destination, then reject symlinks below that root.
    const auto directory = QFileInfo(m_directory).canonicalFilePath();
    const auto testHook = m_filterTestHook;
    const auto loadedTestHook = m_filterLoadedTestHook;
    using FilterResult = QPair<QHash<QString, QList<Segment>>, QHash<QString, QByteArray>>;
    auto *watcher = new QFutureWatcher<FilterResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation, directory] {
        auto result = watcher->result();
        watcher->deleteLater();
        m_filterRunning = false;
        if (generation != m_filterGeneration) {
            startFilteredDisplay();
            return;
        }
        const bool sameRoot = !directory.isEmpty() && QFileInfo(m_directory).canonicalFilePath() == directory;
        for (auto it = result.second.cbegin(); it != result.second.cend(); ++it) {
            const int fd = sameRoot ? openManagedFilterSource(directory, it.key()) : -1;
            const auto identity = filterSourceIdentity(fd);
            if (fd >= 0)
                ::close(fd);
            if (identity.isEmpty() || identity != it.value())
                result.first.remove(it.key());
        }
        m_filteredSegments = result.first;
        refreshSlopeDisplay();
        m_publishingFilter = true;
        emit visibilityChanged();
        m_publishingFilter = false;
    });
    static auto *pool = [] { auto *p = new QThreadPool; p->setMaxThreadCount(2); return p; }();
    watcher->setFuture(QtConcurrent::run(pool, [directory, requests, testHook, loadedTestHook] {
        if (testHook)
            testHook();
        FilterResult result;
        for (const auto &request : requests) {
            QList<Segment> segments;
            const auto options = gpsFilterOptions(request.options);
            QByteArray identity;
            const auto source = loadManagedFilterSource(directory, request.file, identity);
            if (loadedTestHook)
                loadedTestHook();
            if (options && source) {
                const auto filtered = TrackFilter::apply(*source, *options);
                TrackAnalysis analysis;
                QList<OsmAnd::Ref<Gpx::WptPt>> joined;
                QList<int> joinedOriginalIndices;
                QList<RouteInfoRange> joinedRouteInfo;
                bool joinedRouteInfoComplete = true;
                int sourceSegmentIndex = 0;
                int sourceOffset = 0;
                int routeSegmentIndex = 0;
                QList<OsmAnd::Ref<Gpx::TrkSegment>> sourceSegments;
                for (const auto &track : source->tracks)
                    for (const auto &segment : track->segments)
                        sourceSegments.append(segment);
                for (const auto &track : filtered.document->tracks)
                    for (const auto &segment : track->segments) {
                        // Filtered points retain their source object identity. Recover
                        // their original indices before decoding indexed route metadata.
                        while (sourceSegmentIndex < sourceSegments.size()) {
                            const auto &candidate = sourceSegments.at(sourceSegmentIndex);
                            if (!segment->points.isEmpty() && candidate->points.contains(segment->points.first()))
                                break;
                            if (!candidate->points.isEmpty()) {
                                ++routeSegmentIndex;
                                joinedRouteInfoComplete = false;
                            }
                            sourceOffset += candidate->points.size();
                            ++sourceSegmentIndex;
                        }
                        if (sourceSegmentIndex >= sourceSegments.size())
                            continue;
                        const auto &original = sourceSegments.at(sourceSegmentIndex);
                        QList<int> indices;
                        int searchFrom = 0;
                        for (const auto &point : segment->points) {
                            const int index = original->points.indexOf(point, searchFrom);
                            if (index < 0) {
                                indices.clear();
                                break;
                            }
                            indices.append(index);
                            searchFrom = index + 1;
                        }
                        QList<int> routePointIndexes;
                        if (routeSegmentIndex < source->routes.size() && source->routes.at(routeSegmentIndex))
                            for (const auto &point : source->routes.at(routeSegmentIndex)->points) {
                                bool ok = false;
                                const int index = point ? point->getValues().value(QStringLiteral("trkpt_idx")).toInt(&ok) : -1;
                                routePointIndexes.append(ok ? index : -1);
                            }
                        const auto routeInfo = RouteInfoSegments::decode(*original, routePointIndexes);
                        const auto previousCount = segments.size();
                        joined.append(segment->points);
                        appendSegments(segments, analysis, segment->points, gpxColor(*segment, gpxColor(*track, 0)), {});
                        for (auto i = previousCount; i < segments.size(); ++i) {
                            auto &rendered = segments[i];
                            if (indices.size() != segment->points.size())
                                continue;
                            for (auto &index : rendered.originalIndices)
                                index = indices.at(index);
                            for (auto &index : rendered.originalFirstIndices)
                                index = indices.at(index);
                            if (routeInfo)
                                rendered.routeInfo = *routeInfo;
                        }
                        if (!joinedOriginalIndices.isEmpty() && !segment->points.isEmpty()) {
                            const auto &a = joined.at(joined.size() - segment->points.size() - 1)->position;
                            const auto &b = segment->points.first()->position;
                            if (a.latitude != b.latitude || a.longitude != b.longitude)
                                joinedRouteInfoComplete = false;
                        }
                        if (!routeInfo || routeInfo->isEmpty() || routeInfo->first().firstEdge != 0
                            || routeInfo->last().endEdge != original->points.size() - 1
                            || indices.size() != segment->points.size())
                            joinedRouteInfoComplete = false;
                        else
                            for (auto range : *routeInfo) {
                                range.firstEdge += sourceOffset;
                                range.endEdge += sourceOffset;
                                joinedRouteInfo.append(range);
                            }
                        for (int index : indices)
                            joinedOriginalIndices.append(sourceOffset + index);
                        sourceOffset += original->points.size();
                        if (!original->points.isEmpty())
                            ++routeSegmentIndex;
                        ++sourceSegmentIndex;
                    }
                if (request.joined && segments.size() > 1) {
                    segments.clear();
                    analysis = {};
                    appendSegments(segments, analysis, joined, gpxColor(*filtered.document, 0), {});
                    for (auto &rendered : segments) {
                        if (joinedOriginalIndices.size() != joined.size())
                            continue;
                        for (auto &index : rendered.originalIndices)
                            index = joinedOriginalIndices.at(index);
                        for (auto &index : rendered.originalFirstIndices)
                            index = joinedOriginalIndices.at(index);
                        if (joinedRouteInfoComplete)
                            rendered.routeInfo = joinedRouteInfo;
                    }
                }
                bool hasTrackPoints = false;
                for (const auto &track : source->tracks)
                    for (const auto &segment : track->segments)
                        hasTrackPoints |= !segment->points.isEmpty();
                if (!hasTrackPoints) {
                    analysis = {};
                    for (const auto &route : filtered.document->routes)
                        appendSegments(segments, analysis, route->points, gpxColor(*route, gpxColor(*filtered.document, 0)), {});
                }
            }
            if (options && source) {
                result.first.insert(request.file, segments);
                result.second.insert(request.file, identity);
            }
        }
        return result;
    }));
}

void Tracks::refreshSlopeDisplay()
{
    ++m_slopeGeneration;
    if (m_slopeCancel)
        m_slopeCancel->store(true, std::memory_order_relaxed);
    m_slopeSeries.clear();
    if (!m_slopeRunning)
        startSlopeDisplay();
}

void Tracks::startSlopeDisplay()
{
    using Input = QPair<QList<QPointF>, QList<double>>;
    QHash<QString, QList<Input>> requests;
    for (const auto &track : m_tracks) {
        if (!track.shown || track.appearance.value(QStringLiteral("coloring")).toString() != u"slope")
            continue;
        const auto &segments = track.gpsFilter.isEmpty() || !m_filteredSegments.contains(track.file)
            ? track.segments : m_filteredSegments[track.file];
        auto &inputs = requests[track.file];
        for (const auto &segment : segments)
            inputs.append({segment.points, segment.elevations});
    }
    if (requests.isEmpty())
        return;
    m_slopeCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_slopeCancel;
    const auto testHook = m_slopeTestHook;
    m_slopeWorkerGeneration = m_slopeGeneration;
    m_slopeRunning = true;
    static auto *pool = [] { auto *p = new QThreadPool; p->setMaxThreadCount(2); return p; }();
    m_slopeWorker.setFuture(QtConcurrent::run(pool, [requests, cancel, testHook] {
        if (testHook)
            testHook();
        SlopeSeries result;
        for (auto it = requests.cbegin(); it != requests.cend(); ++it) {
            QList<QPointF> points;
            QList<double> elevations;
            for (const auto &input : it.value()) {
                if (cancel->load(std::memory_order_relaxed) || input.first.size() != input.second.size())
                    return SlopeSeries{};
                points.append(input.first);
                elevations.append(input.second);
            }
            const auto slopes = TrackSlope::calculate(points, elevations, *cancel);
            if (!slopes) {
                if (cancel->load(std::memory_order_relaxed))
                    return SlopeSeries{};
                continue; // An over-budget track falls back to its solid color.
            }
            TrackSlopes series;
            double minimum = 0;
            double maximum = 0;
            for (const double slope : *slopes) {
                if (cancel->load(std::memory_order_relaxed))
                    return SlopeSeries{};
                if (std::isfinite(slope)) {
                    minimum = std::min(minimum, slope);
                    maximum = std::max(maximum, slope);
                }
            }
            // Each side of the relative palette is scaled independently, with zero fixed.
            series.downhillScale = minimum < 0 ? -minimum : std::max(maximum, 1.0);
            series.uphillScale = maximum > 0 ? maximum : std::max(-minimum, 1.0);
            qsizetype offset = 0;
            for (const auto &input : it.value()) {
                series.segments.append(slopes->mid(offset, input.first.size()));
                offset += input.first.size();
            }
            result.insert(it.key(), series);
        }
        return result;
    }));
}

QList<Tracks::Segment> Tracks::visibleSegments() const
{
    QList<Segment> segments;
    for (const auto &track : m_tracks) {
        if (!track.shown)
            continue;
        const auto &displaySegments = track.gpsFilter.isEmpty() || !m_filteredSegments.contains(track.file)
            ? track.segments : m_filteredSegments[track.file];
        const auto color = QColor::fromString(track.appearance.value(QStringLiteral("color")).toString());
        const auto width = track.appearance.value(QStringLiteral("width")).toString();
        const auto coloring = track.appearance.value(QStringLiteral("coloring")).toString();
        const bool speedColoring = coloring == u"speed";
        const bool elevationColoring = coloring == u"elevation";
        const bool slopeColoring = coloring == u"slope";
        const auto paletteName = track.appearance.value(QStringLiteral("gradientPalette")).toString();
        const auto palettePrefix = trackPalettePrefix(coloring);
        TrackPalette palette;
        bool relativeSlope = false;
        if (!palettePrefix.isEmpty() && validPathName(paletteName)) {
            const QDir folder(QDir(m_directory).filePath(QStringLiteral("../color-palette")));
            const auto suffix = paletteName + QStringLiteral(".txt");
            const auto path = folder.filePath(palettePrefix + suffix);
            // Preserve fixed palettes and their saved names if both files have the same name.
            const QFileInfo fixed(path);
            relativeSlope = slopeColoring && !fixed.exists() && !fixed.isSymLink();
            palette = relativeSlope
                ? readTrackPalette(folder.filePath(relativeSlopePrefix + suffix), TrackPaletteRange::RelativeSlope)
                : readTrackPalette(path, slopeColoring ? TrackPaletteRange::FixedSlope : TrackPaletteRange::Relative);
            relativeSlope = relativeSlope && !palette.stops.isEmpty();
        }
        double maximum = 0;
        double minimum = std::numeric_limits<double>::infinity();
        if (speedColoring)
            for (const auto &segment : displaySegments)
                for (double speed : segment.speeds)
                    if (std::isfinite(speed) && speed > maximum)
                        maximum = speed;
        if (elevationColoring) {
            double highest = -std::numeric_limits<double>::infinity();
            for (const auto &segment : displaySegments)
                for (double elevation : segment.elevations)
                    if (std::isfinite(elevation)) {
                        minimum = std::min(minimum, elevation);
                        highest = std::max(highest, elevation);
                    }
            if (std::isfinite(minimum))
                maximum = std::max(highest, minimum + 50.0);
        }
        int segmentIndex = 0;
        for (auto segment : displaySegments) {
            if (slopeColoring && m_slopeSeries.contains(track.file)) {
                const auto &series = m_slopeSeries[track.file];
                if (segmentIndex < series.segments.size()
                    && series.segments[segmentIndex].size() == segment.points.size()) {
                    static const TrackPaletteStops defaultSlopeColors{
                        {-1, QColor(0, 0, 255)}, {-0.15, QColor(0, 255, 255)}, {-0.05, QColor(46, 185, 0)},
                        {0, QColor(200, 200, 200)}, {0.05, QColor(255, 222, 2)},
                        {0.15, QColor(255, 1, 1)}, {1, QColor(130, 1, 255)}};
                    const auto &stops = palette.stops.isEmpty() ? defaultSlopeColors : palette.stops;
                    for (double value : series.segments[segmentIndex]) {
                        if (relativeSlope)
                            value /= value < 0 ? series.downhillScale : series.uphillScale;
                        segment.colors.append(std::isfinite(value) ? interpolateTrackColor(stops, value)
                                                                  : palette.missingColor);
                    }
                }
            }
            const auto importedRouteInfo = track.appearance.value(QStringLiteral("coloring"),
                track.appearance.value(QStringLiteral("unsupportedColoring"))).toString();
            if (importedRouteInfo.startsWith(QStringLiteral("route_info_")))
                segment.routeInfoAttribute = QStringLiteral("routeInfo_") + importedRouteInfo.mid(11);
            else if (importedRouteInfo.startsWith(QStringLiteral("routeInfo_")))
                segment.routeInfoAttribute = importedRouteInfo;
            segment.showArrows = track.appearance.value(QStringLiteral("showArrows"), false).toBool();
            const bool showEndpoints = track.appearance.value(QStringLiteral("showStartFinish"), true).toBool();
            segment.start = showEndpoints && segmentIndex == 0;
            segment.finish = showEndpoints && segmentIndex == displaySegments.size() - 1;
            ++segmentIndex;
            segment.visualization = track.appearance.value(QStringLiteral("visualization")).toString();
            segment.lineStyle = track.appearance.value(QStringLiteral("lineStyle"), QStringLiteral("solid")).toString();
            segment.linePosition = track.appearance.value(QStringLiteral("linePosition"), QStringLiteral("top")).toString();
            segment.wallColor = track.appearance.value(QStringLiteral("wallColor"), QStringLiteral("none")).toString();
            segment.exaggeration = track.appearance.value(QStringLiteral("exaggeration"), 1.0).toDouble();
            segment.fixedHeight = track.appearance.value(QStringLiteral("fixedHeight"), 1000.0).toDouble();
            if (color.isValid())
                segment.color = color.rgba();
            if (!width.isEmpty())
                segment.width = width;
            if (speedColoring || elevationColoring) {
                const auto &values = speedColoring ? segment.speeds : segment.elevations;
                for (double value : values) {
                    if (!std::isfinite(value) || (speedColoring && (value < 0 || maximum <= 0))
                        || (elevationColoring && !std::isfinite(minimum))) {
                        segment.colors.append(0xffc8c8c8);
                        continue;
                    }
                    const double ratio = speedColoring ? std::min(1.0, value / maximum)
                                                       : std::clamp((value - minimum) / (maximum - minimum), 0.0, 1.0);
                    if (!palette.stops.isEmpty()) {
                        segment.colors.append(interpolateTrackColor(palette.stops, ratio));
                        continue;
                    }
                    const QColor from = ratio <= 0.5 ? QColor(90, 220, 95) : QColor(212, 239, 50);
                    const QColor to = ratio <= 0.5 ? QColor(212, 239, 50) : QColor(243, 55, 77);
                    const double t = ratio <= 0.5 ? ratio * 2 : (ratio - 0.5) * 2;
                    segment.colors.append(QColor(int(from.red() + t * (to.red() - from.red())),
                                                 int(from.green() + t * (to.green() - from.green())),
                                                 int(from.blue() + t * (to.blue() - from.blue()))).rgba());
                }
            }
            if (segment.wallColor == QStringLiteral("altitude") || segment.wallColor == QStringLiteral("speed")
                || segment.wallColor == QStringLiteral("slope")) {
                QList<double> values;
                for (qsizetype i = 0; i < segment.points.size(); ++i) {
                    double value = segment.wallColor == QStringLiteral("speed") ? segment.speeds.value(i)
                        : segment.elevations.value(i);
                    if (segment.wallColor == QStringLiteral("slope")) {
                        value = 0;
                        if (i > 0) {
                            const auto a = segment.points.at(i - 1), b = segment.points.at(i);
                            double distance = 0;
                            GeographicLib::Geodesic::WGS84().Inverse(a.y(), a.x(), b.y(), b.x(), distance);
                            if (distance > 0)
                                value = 100 * (segment.elevations.at(i) - segment.elevations.at(i - 1)) / distance;
                        }
                    }
                    values.append(value);
                }
                double low = std::numeric_limits<double>::infinity(), high = -low;
                for (double value : values)
                    if (std::isfinite(value)) {
                        low = std::min(low, value);
                        high = std::max(high, value);
                    }
                for (double value : values) {
                    const double ratio = std::isfinite(value) && high > low
                        ? std::clamp((value - low) / (high - low), 0.0, 1.0) : 0.5;
                    segment.wallColors.append(QColor::fromHsvF((1 - ratio) / 3, 0.8, 0.9).rgba());
                }
            }
            segments.append(std::move(segment));
        }
    }
    return segments;
}

QList<Tracks::WaypointPin> Tracks::visibleWaypointPins() const
{
    QList<WaypointPin> pins;
    for (const auto &track : m_tracks) {
        if (!track.shown)
            continue;
        const auto waypoints = track.overview.value(QStringLiteral("waypoints")).toList();
        const auto groupStyles = track.overview.value(QStringLiteral("waypointGroupAppearance")).toMap();
        for (const auto &entry : waypoints) {
            const auto waypoint = entry.toMap();
            if (track.hiddenWaypointGroups.contains(waypoint.value(QStringLiteral("category")).toString()))
                continue;
            auto rendered = waypoint;
            const auto group = groupStyles.value(waypoint.value(QStringLiteral("category")).toString()).toMap();
            for (const auto &key : {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background")}) {
                rendered.insert(QStringLiteral("effective_") + key,
                                waypoint.value(key).toString().isEmpty() ? group.value(key) : waypoint.value(key));
            }
            pins.append({waypoint.value(QStringLiteral("location")).toPointF(), track.file, rendered});
        }
    }
    return pins;
}

QGeoRectangle Tracks::bounds(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).bounds : QGeoRectangle();
}

std::shared_ptr<const OsmAnd::GpxDocument> Tracks::document(int row) const
{
    return documentForFile(fileName(row));
}

std::shared_ptr<const OsmAnd::GpxDocument> Tracks::documentForFile(const QString &fileName) const
{
    const auto path = managedFilePath(fileName);
    return path.isEmpty() ? nullptr : Gpx::loadFrom(path);
}

QVariantMap Tracks::gpsFilterLimits(const QString &fileName) const
{
    const auto source = document(rowForFile(fileName));
    if (!source)
        return {};
    const auto limits = TrackFilter::limits(*source);
    QVariantMap result;
    const auto insert = [&result](const QString &name, const std::optional<TrackFilter::Range> &range) {
        if (range)
            result.insert(name, QVariantList{range->minimum, range->maximum});
    };
    insert(QStringLiteral("speed"), limits.speed);
    insert(QStringLiteral("altitude"), limits.altitude);
    insert(QStringLiteral("hdop"), limits.hdop);
    return result;
}

QVariantMap Tracks::gpsFilterSettings(const QString &fileName) const
{
    const int row = rowForFile(fileName);
    return row < 0 ? QVariantMap{} : m_tracks.at(row).gpsFilter;
}

bool Tracks::setGpsFilterSettings(const QString &fileName, const QVariantMap &options)
{
    const int row = rowForFile(fileName);
    if (row < 0 || managedFilePath(fileName).isEmpty()) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }
    if (!options.isEmpty() && !gpsFilterOptions(options)) {
        setError(tr("Check the GPS filter limits."));
        return false;
    }
    auto &track = m_tracks[row];
    const auto previous = std::exchange(track.gpsFilter, options);
    saveSettings();
    if (!m_error.isEmpty()) {
        track.gpsFilter = previous;
        return false;
    }
    refreshFilteredDisplay();
    m_publishingFilter = true;
    emit visibilityChanged();
    m_publishingFilter = false;
    return true;
}

QVariantMap Tracks::previewGpsFilter(const QString &fileName, const QVariantMap &options) const
{
    const auto parsed = gpsFilterOptions(options);
    if (!parsed)
        return {};
    const auto source = document(rowForFile(fileName));
    if (!source)
        return {};
    const auto result = TrackFilter::apply(*source, *parsed);
    return {{QStringLiteral("input"), result.inputPoints}, {QStringLiteral("retained"), result.retainedPoints}};
}

QString Tracks::filteredTrackNameError(const QString &fileName, const QString &name) const
{
    return filteredTrackNameError(fileName, name, parentFolder(fileName));
}

QString Tracks::filteredTrackNameError(const QString &fileName, const QString &name,
                                        const QString &destination) const
{
    const auto stem = trackStem(name);
    if (stem.isEmpty())
        return tr("Enter a valid track name.");
    if (rowForFile(fileName) < 0)
        return tr("Could not read the original GPX track.");
    const auto folder = folderPath(destination);
    if (folder.isEmpty())
        return tr("The destination track folder is unavailable.");
    const QFileInfo target(QDir(folder).filePath(stem + QStringLiteral(".gpx")));
    if (target.exists() || target.isSymLink())
        return tr("A track with that name already exists.");
    return {};
}

bool Tracks::saveFilteredTrack(const QString &fileName, const QString &name, const QVariantMap &options)
{
    return saveFilteredTrack(fileName, name, options, parentFolder(fileName));
}

bool Tracks::saveFilteredTrack(const QString &fileName, const QString &name, const QVariantMap &options,
                               const QString &destination)
{
    const auto parsed = gpsFilterOptions(options);
    if (!parsed) {
        setError(tr("Check the GPS filter limits."));
        return false;
    }
    const auto source = document(rowForFile(fileName));
    if (!source) {
        setError(tr("Could not read the original GPX track."));
        return false;
    }
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return false;
    }

    const auto result = TrackFilter::apply(*source, *parsed);
    if (result.retainedPoints == 0) {
        setError(tr("No track points match the filter."));
        return false;
    }
    static const QString osmandPrefix = QStringLiteral("osmand");
    const QSet<QString> filterTags{
        QStringLiteral("smoothing_threshold"), QStringLiteral("min_filter_speed"),
        QStringLiteral("max_filter_speed"), QStringLiteral("min_filter_altitude"),
        QStringLiteral("max_filter_altitude"), QStringLiteral("max_filter_hdop")
    };
    auto &extensions = result.document->extensions;
    extensions.erase(std::remove_if(extensions.begin(), extensions.end(), [&filterTags](const auto &extension) {
        return filterTags.contains(extension->name) && extension->prefix == osmandPrefix;
    }), extensions.end());
    QMap<QString, QString> filterExtensions{
        {QStringLiteral("smoothing_threshold"), QString::number(parsed->smoothingMeters)}
    };
    const auto addRange = [&filterExtensions](const QString &minimumTag, const QString &maximumTag,
                                               const std::optional<TrackFilter::Range> &range) {
        if (range) {
            filterExtensions.insert(minimumTag, QString::number(range->minimum, 'g', 17));
            filterExtensions.insert(maximumTag, QString::number(range->maximum, 'g', 17));
        }
    };
    addRange(QStringLiteral("min_filter_speed"), QStringLiteral("max_filter_speed"), parsed->speed);
    addRange(QStringLiteral("min_filter_altitude"), QStringLiteral("max_filter_altitude"), parsed->altitude);
    if (parsed->maximumHdop)
        filterExtensions.insert(QStringLiteral("max_filter_hdop"),
                                QString::number(*parsed->maximumHdop, 'g', 17));
    for (auto it = filterExtensions.cbegin(); it != filterExtensions.cend(); ++it) {
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->prefix = QStringLiteral("osmand");
        extension->name = it.key();
        extension->value = it.value();
        // addExtension removes all extensions sharing this local name, including
        // unrelated vendor namespaces; append after removing only stale osmand tags.
        extensions.append(extension);
    }
    const auto relative = childPath(destination, stem + QStringLiteral(".gpx"));
    const auto path = QDir(m_directory).filePath(relative);
    const auto nameError = filteredTrackNameError(fileName, name, destination);
    if (!nameError.isEmpty()) {
        setError(nameError);
        return false;
    }
    QTemporaryFile staging(QFileInfo(path).dir().filePath(QStringLiteral(".osmlin-filtered-XXXXXX")));
    if (!staging.open() || !result.document->saveTo(staging, path, QStringLiteral("osmlin"))
        || !staging.flush()) {
        setError(tr("Could not save the GPX track."));
        return false;
    }

    auto track = load(staging.fileName());
    if (!hasContent(track)) {
        setError(tr("Too few track points remain to save a GPX track."));
        return false;
    }
    if (m_filteredCopyPublishTestHook)
        m_filteredCopyPublishTestHook();
    staging.setAutoRemove(false);
    if (!renameWithoutReplacement(staging.fileName(), path)) {
        QFile::remove(staging.fileName());
        const auto error = filteredTrackNameError(fileName, name, destination);
        setError(error.isEmpty() ? tr("Could not save the GPX track.") : error);
        return false;
    }
    track.file = relative;
    track.name = stem;
    track.shown = false;
    addTrack(std::move(track));
    saveSettings();
    return true;
}

int Tracks::rowForFile(const QString &fileName) const
{
    const auto it = std::find_if(m_tracks.cbegin(), m_tracks.cend(), [&fileName](const Track &track) {
        return track.file == fileName;
    });
    return it == m_tracks.cend() ? -1 : std::distance(m_tracks.cbegin(), it);
}

int Tracks::existingRowForFile(const QString &fileName) const
{
    const int row = rowForFile(fileName);
    return row >= 0 && QFileInfo(QDir(m_directory).filePath(fileName)).isFile() ? row : -1;
}

QGeoCoordinate Tracks::historyStartForFile(const QString &fileName) const
{
    const int row = existingRowForFile(fileName);
    return row < 0 ? QGeoCoordinate() : m_tracks.at(row).historyAnalysisStart;
}

QString Tracks::fileName(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).file : QString();
}

QList<Tracks::Waypoint> Tracks::waypoints(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).waypoints : QList<Waypoint>{};
}

bool Tracks::isShown(int row) const
{
    return row >= 0 && row < rowCount() && m_tracks.at(row).shown;
}

QStringList Tracks::shownFiles() const
{
    QStringList files;
    for (const auto &track : m_tracks) {
        if (track.shown)
            files.append(track.file);
    }
    return files;
}

bool Tracks::setWaypointVisitedAt(int row, int waypoint, qint64 visitedAt)
{
    if (row < 0 || row >= rowCount())
        return false;
    auto &track = m_tracks[row];
    auto match = std::find_if(track.waypoints.begin(), track.waypoints.end(), [waypoint](const Waypoint &point) {
        return point.index == waypoint;
    });
    if (match == track.waypoints.end())
        return false;
    const auto path = managedFilePath(track.file);
    const auto gpx = path.isEmpty() ? nullptr : Gpx::loadFrom(path);
    if (!gpx || waypoint >= gpx->points.size()) {
        setError(tr("The GPX waypoint no longer exists."));
        return false;
    }
    auto &point = gpx->points[waypoint];
    // The native GPX writer rounds coordinates to seven decimal places.
    constexpr double coordinateTolerance = 0.00000005 + 1e-12;
    if (point->name != match->name || point->type != match->category
        || std::abs(point->position.longitude - match->location.x()) > coordinateTolerance
        || std::abs(point->position.latitude - match->location.y()) > coordinateTolerance) {
        setError(tr("The GPX waypoint has changed."));
        return false;
    }
    point->removeExtension(visitedDate);
    if (visitedAt) {
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->name = visitedDate;
        extension->value = QDateTime::fromMSecsSinceEpoch(visitedAt, QTimeZone::UTC).toString(Qt::ISODateWithMs);
        point->addExtension(extension);
    }
    if (!writeGpx(*gpx, path))
        return false;
    match->passed = visitedAt != 0;
    match->visitedAt = visitedAt;
    const QFileInfo info(path);
    track.modified = info.lastModified().toMSecsSinceEpoch();
    track.fileSize = info.size();
    track.created = creationTime(*gpx);
    setError({});
    emit dataChanged(index(row), index(row));
    emit waypointsChanged();
    return true;
}

bool Tracks::addWaypoint(const QString &fileName, const QPointF &location,
                         const QString &name, const QString &category, const QString &description,
                         const QVariantMap &appearance)
{
    QVariantMap point{{QStringLiteral("location"), location},
        {QStringLiteral("name"), name}, {QStringLiteral("category"), category},
        {QStringLiteral("description"), description}};
    for (auto it = appearance.cbegin(); it != appearance.cend(); ++it)
        point.insert(it.key(), it.value());
    return editWaypoint(fileName, {}, point);
}

bool Tracks::updateWaypoint(const QString &fileName, const QVariantMap &original,
                            const QString &name, const QString &category, const QString &description,
                            const QVariantMap &appearance)
{
    if (original.isEmpty())
        return false;
    QVariantMap point{{QStringLiteral("location"), original.value(QStringLiteral("location"))},
        {QStringLiteral("name"), name}, {QStringLiteral("category"), category},
        {QStringLiteral("description"), description}};
    for (const auto &key : {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background"), QStringLiteral("address")})
        point.insert(key, appearance.value(key, original.value(key)));
    return editWaypoint(fileName, original, point);
}

bool Tracks::removeWaypoint(const QString &fileName, const QVariantMap &original)
{
    return !original.isEmpty() && editWaypoint(fileName, original, {});
}

QVariantList Tracks::waypointGroups(int row) const
{
    QVariantList result;
    if (row < 0 || row >= rowCount()) return result;
    QMap<QString, int> counts;
    const auto &track = m_tracks.at(row);
    for (const auto &point : track.waypoints) ++counts[point.category];
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        result.append(QVariantMap{{QStringLiteral("name"), it.key()},
            {QStringLiteral("count"), it.value()},
            {QStringLiteral("visible"), !track.hiddenWaypointGroups.contains(it.key())}});
    return result;
}

bool Tracks::setWaypointGroupVisible(const QString &fileName, const QString &group, bool visible)
{
    const int row = rowForFile(fileName);
    const auto path = managedFilePath(fileName);
    if (row < 0 || path.isEmpty()) return false;
    const auto &track = m_tracks.at(row);
    if (std::none_of(track.waypoints.cbegin(), track.waypoints.cend(),
                     [&](const Waypoint &point) { return point.category == group; })) {
        setError(tr("The waypoint group no longer exists."));
        return false;
    }
    if (TrackWaypoints::setGroupHidden(path, group, !visible) != TrackWaypoints::Result::Saved) {
        setError(tr("Could not save the GPX track."));
        return false;
    }
    auto updated = load(path, nullptr, nullptr, nullptr, track.joinSegments);
    updated.file = fileName;
    updated.shown = track.shown;
    updated.appearance = track.appearance;
    updated.splitOverride = track.splitOverride;
    updated.gpsFilter = track.gpsFilter;
    m_tracks[row] = std::move(updated);
    setError({});
    emit dataChanged(index(row), index(row));
    emit waypointsChanged();
    emit visibilityChanged();
    return true;
}

bool Tracks::updateWaypointGroup(const QString &fileName, const QString &group, const QVariantMap &changes)
{
    const int row = rowForFile(fileName);
    const auto path = managedFilePath(fileName);
    if (row < 0 || path.isEmpty() || changes.isEmpty()) return false;
    const auto &track = m_tracks.at(row);
    const auto items = track.overview.value(QStringLiteral("waypoints")).toList();
    const auto newGroup = changes.contains(QStringLiteral("category"))
        ? changes.value(QStringLiteral("category")).toString().trimmed() : group;
    const bool renameGroup = newGroup != group;
    const bool updatePointsAppearance = changes.value(QStringLiteral("updatePointsAppearance"), true).toBool();
    if (renameGroup && std::any_of(track.waypoints.cbegin(), track.waypoints.cend(),
                                  [&](const Waypoint &point) { return point.category == newGroup; })) {
        setError(tr("A waypoint group with this name already exists."));
        return false;
    }
    QMap<int, TrackWaypoints::Point> originals, replacements;
    for (const auto &item : items) {
        const auto data = item.toMap();
        if (data.value(QStringLiteral("category")).toString() != group) continue;
        const int pointIndex = data.value(QStringLiteral("index")).toInt();
        TrackWaypoints::Point point{data.value(QStringLiteral("location")).toPointF(),
            data.value(QStringLiteral("name")).toString(), group,
            data.value(QStringLiteral("description")).toString(), data.value(QStringLiteral("color")).toString(),
            data.value(QStringLiteral("icon")).toString(), data.value(QStringLiteral("background")).toString(),
            data.value(QStringLiteral("address")).toString()};
        originals.insert(pointIndex, point);
        if (changes.contains(QStringLiteral("category"))) point.category = changes.value(QStringLiteral("category")).toString().trimmed();
        if (updatePointsAppearance && changes.contains(QStringLiteral("color"))) point.color = changes.value(QStringLiteral("color")).toString();
        if (updatePointsAppearance && changes.contains(QStringLiteral("icon"))) point.icon = changes.value(QStringLiteral("icon")).toString();
        if (updatePointsAppearance && changes.contains(QStringLiteral("background"))) point.background = changes.value(QStringLiteral("background")).toString();
        if (!point.color.isEmpty() && !QColor::fromString(point.color).isValid()) {
            setError(tr("Enter a color such as #e6a530."));
            return false;
        }
        replacements.insert(pointIndex, point);
    }
    QVariantMap groupAppearance;
    for (const auto &key : {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background")})
        if (changes.contains(key))
            groupAppearance.insert(key, changes.value(key));
    const auto color = groupAppearance.value(QStringLiteral("color")).toString();
    if (!color.isEmpty() && !QColor::fromString(color).isValid()) {
        setError(tr("Enter a color such as #e6a530."));
        return false;
    }
    const auto result = TrackWaypoints::writeBatch(path, originals, replacements, group, newGroup, renameGroup,
                                                   groupAppearance);
    if (result != TrackWaypoints::Result::Saved) {
        setError(result == TrackWaypoints::Result::Changed ? tr("The GPX waypoint has changed.")
                                                            : tr("Could not save the GPX track."));
        return false;
    }
    auto updated = load(path, nullptr, nullptr, nullptr, track.joinSegments);
    updated.file = fileName;
    updated.shown = track.shown;
    updated.appearance = track.appearance;
    updated.splitOverride = track.splitOverride;
    updated.gpsFilter = track.gpsFilter;
    m_tracks[row] = std::move(updated);
    setError({});
    emit dataChanged(index(row), index(row));
    emit waypointsChanged();
    emit visibilityChanged();
    return true;
}

bool Tracks::removeSegment(const QString &fileName, const QVariantMap &choice)
{
    const int row = rowForFile(fileName);
    const auto path = managedFilePath(fileName);
    bool indexValid = false;
    bool countValid = false;
    const int selected = choice.value(QStringLiteral("segment")).toInt(&indexValid);
    const int count = choice.value(QStringLiteral("segmentCount")).toInt(&countValid);
    const auto expected = choice.value(QStringLiteral("revision")).toByteArray();
    QFile input(path);
    if (row < 0 || path.isEmpty() || !indexValid || !countValid || expected.isEmpty()
        || !input.open(QIODevice::ReadOnly)) {
        setError(tr("The GPX segment is no longer available."));
        return false;
    }
    const auto source = input.readAll();
    if (input.error() != QFileDevice::NoError
        || QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex() != expected) {
        setError(tr("The GPX track has changed."));
        return false;
    }
    QByteArray output;
    if (!TrackSegments::remove(source, output, selected, count)) {
        setError(tr("Could not read the GPX segments."));
        return false;
    }
    QTemporaryFile preview;
    if (!preview.open() || preview.write(output) != output.size() || !preview.flush()) {
        setError(tr("Could not save the GPX track."));
        return false;
    }
    if (!hasContent(load(preview.fileName()))) {
        setError(tr("Delete the track to remove its last geometry."));
        return false;
    }
    // Recheck immediately before replacement; QSaveFile keeps the old file on failure.
    input.close();
    if (!input.open(QIODevice::ReadOnly) || input.readAll() != source || input.error() != QFileDevice::NoError) {
        setError(tr("The GPX track has changed."));
        return false;
    }
    input.close();
    QSaveFile destination(path);
    if (!destination.open(QIODevice::WriteOnly) || destination.write(output) != output.size()
        || !destination.commit()) {
        setError(tr("Could not save the GPX track."));
        return false;
    }
    const auto &track = m_tracks.at(row);
    auto updated = load(path, nullptr, nullptr, nullptr, track.joinSegments);
    updated.file = fileName;
    updated.shown = track.shown;
    updated.appearance = track.appearance;
    updated.splitOverride = track.splitOverride;
    updated.gpsFilter = track.gpsFilter;
    m_tracks[row] = std::move(updated);
    setError({});
    emit dataChanged(index(row), index(row));
    emit visibilityChanged();
    emit waypointsChanged();
    return true;
}

bool Tracks::editWaypoint(const QString &fileName, const QVariantMap &original, const QVariantMap &replacement)
{
    const int row = rowForFile(fileName);
    const auto path = managedFilePath(fileName);
    if (row < 0 || path.isEmpty()) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }

    const auto toPoint = [](const QVariantMap &data) {
        return TrackWaypoints::Point{data.value(QStringLiteral("location")).toPointF(),
            data.value(QStringLiteral("name")).toString(), data.value(QStringLiteral("category")).toString(),
            data.value(QStringLiteral("description")).toString(),
            data.value(QStringLiteral("color")).toString(), data.value(QStringLiteral("icon")).toString(),
            data.value(QStringLiteral("background")).toString(), data.value(QStringLiteral("address")).toString()};
    };
    const auto previous = toPoint(original);
    auto next = toPoint(replacement);
    const auto &track = m_tracks.at(row);
    bool indexValid = false;
    const int waypoint = original.value(QStringLiteral("index")).toInt(&indexValid);
    if (!original.isEmpty() && (!indexValid || waypoint < 0
        || !original.value(QStringLiteral("location")).canConvert<QPointF>())) {
        setError(tr("The GPX waypoint has changed."));
        return false;
    }
    if (replacement.isEmpty() && track.waypoints.size() == 1
        && track.segments.isEmpty() && !track.canJoinSegments) {
        setError(tr("Delete the track to remove its only waypoint."));
        return false;
    }
    if (!replacement.isEmpty()) {
        next.name = next.name.trimmed();
        next.category = next.category.trimmed();
        if (!next.color.isEmpty() && !QColor::fromString(next.color).isValid()) {
            setError(tr("Enter a color such as #e6a530."));
            return false;
        }
        if (!replacement.value(QStringLiteral("location")).canConvert<QPointF>()
            || !QGeoCoordinate(next.location.y(), next.location.x()).isValid()) {
            setError(tr("The waypoint location is invalid."));
            return false;
        }
    }

    const auto result = TrackWaypoints::write(path, waypoint, original.isEmpty() ? nullptr : &previous,
                                              replacement.isEmpty() ? nullptr : &next);
    if (result != TrackWaypoints::Result::Saved) {
        setError(result == TrackWaypoints::Result::Changed ? tr("The GPX waypoint has changed.")
                                                               : tr("Could not save the GPX track."));
        return false;
    }

    auto updated = load(path, nullptr, nullptr, nullptr, track.joinSegments);
    updated.file = fileName;
    updated.shown = track.shown;
    updated.appearance = track.appearance;
    updated.splitOverride = track.splitOverride;
    updated.gpsFilter = track.gpsFilter;
    m_tracks[row] = std::move(updated);
    setError({});
    emit dataChanged(index(row), index(row));
    emit waypointsChanged();
    return true;
}

QVariantMap Tracks::overview(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).overview : QVariantMap();
}

QVariantList Tracks::activityOptions() const
{
    return TrackActivity::options();
}

QString Tracks::activity(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).activity : QString();
}

bool Tracks::setActivity(const QString &fileName, const QString &activity)
{
    const int row = rowForFile(fileName);
    const auto path = managedFilePath(fileName);
    if (row < 0 || path.isEmpty()) {
        setError(tr("The track no longer exists."));
        return false;
    }
    if (!activity.isEmpty() && TrackActivity::label(activity).isEmpty()) {
        setError(tr("Unknown track activity."));
        return false;
    }
    if (!TrackActivity::write(path, activity)) {
        setError(tr("Could not save the track activity."));
        return false;
    }

    auto &track = m_tracks[row];
    const QFileInfo info(path);
    track.activity = activity;
    track.modified = info.lastModified().toMSecsSinceEpoch();
    track.fileSize = info.size();
    track.overview.insert(QStringLiteral("activity"), TrackActivity::label(activity));
    setError({});
    emit dataChanged(index(row), index(row));
    return true;
}

QVariantMap Tracks::chart(int row) const
{
    QVariantMap chart;
    const auto path = managedFilePath(fileName(row));
    if (!path.isEmpty())
        load(path, &chart, nullptr, nullptr, m_tracks.at(row).joinSegments);
    return chart;
}

namespace {
QVariantMap analyzeSegment(const QString &path, const QVariantMap &choice, const QVariantMap *split)
{
    bool valid = false;
    const int selected = choice.value(QStringLiteral("segment")).toInt(&valid);
    const auto revision = choice.value(QStringLiteral("revision")).toByteArray();
    QFile input(path);
    if (!valid || selected < 0 || revision.isEmpty() || !input.open(QIODevice::ReadOnly))
        return {};
    const auto source = input.readAll();
    if (input.error() != QFileDevice::NoError
        || QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex() != revision)
        return {};
    QBuffer buffer;
    buffer.setData(source);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    const auto document = OsmAnd::GpxDocument::loadFrom(buffer);
    if (!document)
        return {};
    int index = 0;
    for (const auto &track : document->tracks) {
        for (const auto &segment : track->segments) {
            if (index++ != selected)
                continue;
            TrackAnalysis analysis;
            analysis.collectSamples = true;
            QList<Tracks::Segment> segments;
            appendSegments(segments, analysis, segment->points, 0, {});
            if (!split)
                return analysis.chart();
            const auto type = split->value(splitTypeKey).toString();
            return type == slopeSplit ? analysis.slopeIntervals()
                : analysis.intervals(split->value(splitIntervalKey).toDouble(), type == distanceSplit);
        }
    }
    return {};
}
}

QVariantMap Tracks::segmentChart(int row, const QVariantMap &choice) const
{
    return analyzeSegment(managedFilePath(fileName(row)), choice, nullptr);
}

QVariantMap Tracks::segmentIntervals(int row, const QVariantMap &choice,
                                     const QString &type, double interval) const
{
    const auto options = validatedSplitOptions(type, interval);
    if (options.isEmpty() || type == noSplit)
        return {};
    return analyzeSegment(managedFilePath(fileName(row)), choice, &options);
}

QVariantMap Tracks::splitOptions(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    const auto &track = m_tracks.at(row);
    return track.splitOverride.isEmpty() ? track.importedSplit : track.splitOverride;
}

QVariantMap Tracks::intervals(int row) const
{
    QVariantMap result;
    const auto options = splitOptions(row);
    const auto type = options.value(splitTypeKey).toString();
    const auto path = managedFilePath(fileName(row));
    if (!path.isEmpty() && !type.isEmpty() && type != noSplit)
        load(path, nullptr, &options, &result, m_tracks.at(row).joinSegments);
    return result;
}

bool Tracks::setSplitOptions(int row, const QString &type, double interval)
{
    if (row < 0 || row >= rowCount())
        return false;
    const auto options = validatedSplitOptions(type, interval);
    if (options.isEmpty()) {
        setError(tr("Choose a valid track interval."));
        return false;
    }
    auto &override = m_tracks[row].splitOverride;
    const auto previous = std::exchange(override, options);
    saveSettings();
    if (m_error.isEmpty()) {
        if (previous != override)
            emit backupSettingsChanged();
        return true;
    }
    override = previous;
    return false;
}

bool Tracks::setJoinSegments(int row, bool joined)
{
    if (row < 0 || row >= rowCount())
        return false;
    auto &track = m_tracks[row];
    if (track.joinSegments == joined) {
        setError({});
        return true;
    }
    if (!track.canJoinSegments) {
        setError(tr("This track does not have multiple segments."));
        return false;
    }
    const auto path = managedFilePath(track.file);
    auto updated = path.isEmpty() ? Track{} : load(path, nullptr, nullptr, nullptr, joined);
    if (!updated.canJoinSegments) {
        setError(tr("Could not read the track segments."));
        return false;
    }
    track.joinSegments = joined;
    saveSettings();
    if (!m_error.isEmpty()) {
        track.joinSegments = !joined;
        return false;
    }
    updated.shown = track.shown;
    updated.file = track.file;
    updated.appearance = track.appearance;
    updated.splitOverride = track.splitOverride;
    updated.gpsFilter = track.gpsFilter;
    track = std::move(updated);
    emit dataChanged(index(row), index(row));
    if (track.shown)
        emit visibilityChanged();
    return true;
}

QVariantMap Tracks::appearance(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    auto appearance = m_tracks.at(row).appearance;
    if (appearance.contains(QStringLiteral("coloring")))
        appearance.remove(QStringLiteral("unsupportedColoring"));
    return appearance;
}

QVariantList Tracks::gradientPalettes(const QString &coloring) const
{
    QVariantList result{QVariantMap{{"name", tr("Default")}, {"value", QString()}}};
    const auto prefix = trackPalettePrefix(coloring);
    if (prefix.isEmpty())
        return result;
    const QDir folder(QDir(m_directory).filePath(QStringLiteral("../color-palette")));
    for (const auto &name : folder.entryList({prefix + QStringLiteral("*.txt")}, QDir::Files | QDir::NoSymLinks)) {
        const auto key = name.mid(prefix.size(), name.size() - prefix.size() - 4);
        if (validPathName(key) && (coloring == u"slope" || !key.startsWith(QStringLiteral("fixed_"))))
            result.append(QVariantMap{{"name", key}, {"value", key}});
    }
    if (coloring == u"slope") {
        for (const auto &name : folder.entryList({relativeSlopePrefix + QStringLiteral("*.txt")},
                                                QDir::Files | QDir::NoSymLinks)) {
            const auto key = name.mid(relativeSlopePrefix.size(), name.size() - relativeSlopePrefix.size() - 4);
            const QFileInfo fixed(folder.filePath(prefix + key + QStringLiteral(".txt")));
            if (validPathName(key) && !fixed.exists() && !fixed.isSymLink())
                result.append(QVariantMap{{"name", key}, {"value", key}});
        }
    }
    return result;
}

static TrackPalette readTrackPalette(const QString &path, TrackPaletteRange range)
{
    QFile file(path);
    TrackPalette palette;
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return {};
    const double minimum = range == TrackPaletteRange::Relative ? 0.0
        : range == TrackPaletteRange::FixedSlope ? -5.0 : -1.0;
    const double maximum = range == TrackPaletteRange::FixedSlope ? 5.0 : 1.0;
    for (const auto &line : QString::fromUtf8(file.readAll()).split(u'\n')) {
        const auto text = line.trimmed();
        if (text.isEmpty() || text.startsWith(u'#'))
            continue;
        const auto fields = text.split(u',');
        if (fields.size() < 4 || fields.size() > 5)
            return {};
        bool ok = false;
        const auto stop = fields[0].trimmed();
        const bool missing = range != TrackPaletteRange::Relative && stop == u"NaN";
        const double value = stop.toDouble(&ok);
        if (!missing && (!ok || !std::isfinite(value) || value < minimum || value > maximum))
            return {};
        int components[4] = {0, 0, 0, 255};
        for (int i = 1; i < fields.size(); ++i) {
            components[i - 1] = fields[i].trimmed().toInt(&ok);
            if (!ok || components[i - 1] < 0 || components[i - 1] > 255)
                return {};
        }
        const QColor color(components[0], components[1], components[2], components[3]);
        if (missing)
            palette.missingColor = color.rgba();
        else
            palette.stops.append({value, color});
    }
    auto &stops = palette.stops;
    std::sort(stops.begin(), stops.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (qsizetype i = 1; i < stops.size(); ++i)
        if (stops[i - 1].first == stops[i].first)
            return {};
    return stops.size() >= 2 ? palette : TrackPalette{};
}

bool Tracks::isValidWidth(const QString &width)
{
    bool numeric = false;
    const int pixels = width.toInt(&numeric);
    return width.isEmpty() || width == QStringLiteral("thin") || width == QStringLiteral("medium")
        || width == QStringLiteral("bold") || (numeric && pixels >= 1 && pixels <= 24);
}

bool Tracks::setAppearance(int row, const QString &color, const QString &width)
{
    return setGradientAppearance(row, color, width, {});
}

bool Tracks::setBatchAppearance(const QStringList &files, const QVariantMap &changes)
{
    const auto color = changes.value(QStringLiteral("color")).toString();
    const auto width = changes.value(QStringLiteral("width")).toString();
    const auto coloring = changes.value(QStringLiteral("coloring")).toString();
    if ((!color.isEmpty() && !QColor::isValidColorName(color))
        || !isValidWidth(width) || (!coloring.isEmpty() && coloring != QStringLiteral("speed")
                                     && coloring != QStringLiteral("elevation") && coloring != QStringLiteral("slope")
                                     && coloring != QStringLiteral("routeInfo_surface")
                                     && coloring != QStringLiteral("routeInfo_roadClass")
                                     && coloring != QStringLiteral("routeInfo_smoothness")
                                     && coloring != QStringLiteral("routeInfo_tracktype")
                                     && coloring != QStringLiteral("routeInfo_winter_ice_road"))) {
        setError(tr("Choose a supported track appearance."));
        return false;
    }
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        if (it.key() != QStringLiteral("color") && it.key() != QStringLiteral("width")
            && it.key() != QStringLiteral("coloring") && it.key() != QStringLiteral("showArrows")
            && it.key() != QStringLiteral("showStartFinish") && it.key() != QStringLiteral("visualization")
            && it.key() != QStringLiteral("linePosition") && it.key() != QStringLiteral("wallColor")
            && it.key() != QStringLiteral("exaggeration") && it.key() != QStringLiteral("fixedHeight")
            && it.key() != QStringLiteral("lineStyle") && it.key() != QStringLiteral("split")
            && it.key() != QStringLiteral("gradientPalette")) {
            setError(tr("Choose a supported track appearance."));
            return false;
        }
        if ((it.key() == QStringLiteral("showArrows") || it.key() == QStringLiteral("showStartFinish"))
            && it.value().metaType().id() != QMetaType::Bool) {
            setError(tr("Choose a supported track appearance."));
            return false;
        }
        const auto value = it.value().toString();
        if (it.key() == QStringLiteral("gradientPalette")
            && (value.contains(u'/') || value.contains(u'\\') || value.contains(u".."))) {
            setError(tr("Choose a supported track appearance."));
            return false;
        }
        if (it.key() == QStringLiteral("split")) {
            const auto split = it.value().toMap();
            if (validatedSplitOptions(split.value(splitTypeKey).toString(),
                                      split.value(splitIntervalKey).toDouble()).isEmpty()) {
                setError(tr("Choose a valid track interval."));
                return false;
            }
        }
        if ((it.key() == QStringLiteral("visualization") && !QStringList{"", "altitude", "speed", "fixed_height", "heart_rate", "cadence", "power", "temperature", "sensor_speed"}.contains(value))
            || (it.key() == QStringLiteral("lineStyle") && !QStringList{"solid", "dashed", "dotted"}.contains(value))
            || (it.key() == QStringLiteral("linePosition") && !QStringList{"", "top", "bottom", "top_bottom"}.contains(value))
            || (it.key() == QStringLiteral("wallColor") && !QStringList{"", "none", "solid", "upward_gradient", "downward_gradient", "altitude", "speed", "slope"}.contains(value))) {
            setError(tr("Choose a supported track appearance."));
            return false;
        }
        if (it.key() == QStringLiteral("exaggeration") || it.key() == QStringLiteral("fixedHeight")) {
            bool ok = false;
            const double number = it.value().toDouble(&ok);
            if (!ok || !std::isfinite(number) || number <= 0 || number > 10000) {
                setError(tr("Choose a supported track appearance."));
                return false;
            }
        }
    }
    QSet<int> rows;
    for (const auto &file : files) {
        const int row = rowForFile(file);
        if (row < 0) {
            setError(tr("A selected track no longer exists."));
            return false;
        }
        rows.insert(row);
    }
    QMap<int, QVariantMap> previous;
    QMap<int, QVariantMap> previousSplits;
    bool visible = false;
    for (const int row : rows) {
        auto &track = m_tracks[row];
        previous.insert(row, track.appearance);
        previousSplits.insert(row, track.splitOverride);
        for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
            if (it.key() == QStringLiteral("split")) {
                const auto split = it.value().toMap();
                track.splitOverride = validatedSplitOptions(split.value(splitTypeKey).toString(),
                                                             split.value(splitIntervalKey).toDouble());
            } else
                track.appearance.insert(it.key(), it.value());
        }
        visible |= track.shown && track.appearance != previous.value(row);
    }
    saveSettings();
    if (!m_error.isEmpty()) {
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
            m_tracks[it.key()].appearance = it.value();
            m_tracks[it.key()].splitOverride = previousSplits.value(it.key());
        }
        return false;
    }
    if (visible)
        emit visibilityChanged();
    for (const int row : rows) {
        if (m_tracks.at(row).appearance != previous.value(row)
            || m_tracks.at(row).splitOverride != previousSplits.value(row)) {
            emit backupSettingsChanged();
            break;
        }
    }
    return true;
}

bool Tracks::setGradientAppearance(int row, const QString &color, const QString &width, const QString &coloring)
{
    if (row < 0 || row >= rowCount())
        return false;
    if (!color.isEmpty() && !QColor::isValidColorName(color)) {
        setError(tr("Choose a supported track color."));
        return false;
    }
    if (!isValidWidth(width)) {
        setError(tr("Choose a supported track width."));
        return false;
    }
    if (!coloring.isEmpty() && coloring != QStringLiteral("speed") && coloring != QStringLiteral("elevation")
        && coloring != QStringLiteral("slope")) {
        setError(tr("Choose a supported track coloring."));
        return false;
    }

    auto &track = m_tracks[row];
    const auto previous = track.appearance;
    track.appearance.insert(QStringLiteral("color"), color);
    track.appearance.insert(QStringLiteral("width"), width);
    track.appearance.insert(QStringLiteral("coloring"), coloring);
    saveSettings();
    if (!m_error.isEmpty()) {
        track.appearance = previous;
        return false;
    }
    if (track.shown)
        emit visibilityChanged();
    if (track.appearance != previous)
        emit backupSettingsChanged();
    return true;
}

Tracks::Track Tracks::load(const QString &file, QVariantMap *chart,
                          const QVariantMap *split, QVariantMap *intervals, bool joinSegments)
{
    Track result;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return result;

    // The edit token and segment indexes must describe the same file contents.
    const bool includeSegmentChoices = !chart && !intervals;
    QBuffer snapshot;
    if (includeSegmentChoices) {
        const auto contents = input.readAll();
        if (input.error() != QFileDevice::NoError)
            return result;
        snapshot.setData(contents);
        snapshot.open(QIODevice::ReadOnly);
    }
    const auto document = OsmAnd::GpxDocument::loadFrom(includeSegmentChoices
        ? static_cast<QIODevice &>(snapshot) : static_cast<QIODevice &>(input));
    if (!document)
        return result;

    const QFileInfo info(file);
    result.file = info.fileName();
    result.name = info.completeBaseName();
    result.modified = info.lastModified().toMSecsSinceEpoch();
    result.fileSize = info.size();
    result.created = creationTime(*document);
    const auto color = gpxColor(*document, 0);
    const auto extensions = document->getValues();
    const auto importedPalette = extensions.value(QStringLiteral("color_palette")).toString();
    if (!importedPalette.isEmpty())
        result.appearance.insert(QStringLiteral("gradientPalette"), importedPalette);
    auto importedColoring = extensions.value(QStringLiteral("coloring_type")).toString();
    if (importedColoring == QStringLiteral("route_info_surface"))
        importedColoring = QStringLiteral("routeInfo_surface");
    else if (importedColoring == QStringLiteral("route_info_roadClass"))
        importedColoring = QStringLiteral("routeInfo_roadClass");
    else if (importedColoring == QStringLiteral("route_info_smoothness"))
        importedColoring = QStringLiteral("routeInfo_smoothness");
    else if (importedColoring == QStringLiteral("route_info_tracktype"))
        importedColoring = QStringLiteral("routeInfo_tracktype");
    else if (importedColoring == QStringLiteral("route_info_winter_ice_road"))
        importedColoring = QStringLiteral("routeInfo_winter_ice_road");
    if (importedColoring == QStringLiteral("speed") || importedColoring == QStringLiteral("altitude")
        || importedColoring == QStringLiteral("slope")
        || importedColoring == QStringLiteral("routeInfo_surface")
        || importedColoring == QStringLiteral("routeInfo_roadClass")
        || importedColoring == QStringLiteral("routeInfo_smoothness")
        || importedColoring == QStringLiteral("routeInfo_tracktype")
        || importedColoring == QStringLiteral("routeInfo_winter_ice_road"))
        result.appearance.insert(QStringLiteral("coloring"), importedColoring == QStringLiteral("altitude")
                                 ? QStringLiteral("elevation") : importedColoring);
    else if (importedColoring.startsWith(QStringLiteral("route_info_"))
             || importedColoring.startsWith(QStringLiteral("routeInfo_")))
        result.appearance.insert(QStringLiteral("unsupportedColoring"), importedColoring);
    const auto importedColor = extensions.value(QStringLiteral("color")).toString();
    if (QColor::isValidColorName(importedColor))
        result.appearance.insert(QStringLiteral("color"), importedColor);
    const auto importedWidth = extensions.value(QStringLiteral("width")).toString();
    if (!importedWidth.isEmpty() && isValidWidth(importedWidth))
        result.appearance.insert(QStringLiteral("width"), importedWidth);
    for (const auto &entry : {qMakePair("show_arrows", "showArrows"),
                              qMakePair("show_start_finish", "showStartFinish")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (extensions.contains(key))
            result.appearance.insert(QString::fromLatin1(entry.second),
                                     extensions.value(key).toString().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
    }
    for (const auto &entry : {qMakePair("line_3d_visualization_by_type", "visualization"),
                              qMakePair("line_style", "lineStyle"),
                              qMakePair("line_3d_visualization_position_type", "linePosition"),
                              qMakePair("line_3d_visualization_wall_color_type", "wallColor"),
                              qMakePair("vertical_exaggeration_scale", "exaggeration"),
                              qMakePair("elevation_meters", "fixedHeight")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (extensions.contains(key)) {
            auto value = extensions.value(key).toString();
            if (value == QStringLiteral("none") && key.endsWith(QStringLiteral("by_type")))
                value.clear();
            if (key.endsWith(QStringLiteral("by_type"))) {
                if (value == QStringLiteral("shared_string_speed"))
                    value = QStringLiteral("speed");
                else if (value == QStringLiteral("map_widget_ant_heart_rate"))
                    value = QStringLiteral("heart_rate");
                else if (value == QStringLiteral("map_widget_ant_bicycle_cadence"))
                    value = QStringLiteral("cadence");
                else if (value == QStringLiteral("map_widget_ant_bicycle_power"))
                    value = QStringLiteral("power");
                else if (value == QStringLiteral("shared_string_temperature"))
                    value = QStringLiteral("temperature");
            }
            result.appearance.insert(QString::fromLatin1(entry.second), value);
        }
    }
    result.importedAppearance = result.appearance;
    const auto width = extensions.value(QStringLiteral("width")).toString();
    result.importedSplit = validatedSplitOptions(extensions.value(QStringLiteral("split_type")).toString().toLower(),
                                                 extensions.value(QStringLiteral("split_interval")).toDouble());
    TrackAnalysis analysis;
    analysis.collectSamples = chart || intervals;
    analysis.chartIncludeSectionGaps = !joinSegments;
    QVariantList choices;
    QVariantList segmentChoices;
    int segmentIndex = 0;
    int nonemptySegments = 0;
    int rawNonemptySegments = 0;
    QGeoCoordinate firstNonemptyStart;
    QGeoCoordinate firstMultiPointStart;
    int routeSegmentIndex = 0;
    QList<OsmAnd::Ref<Gpx::WptPt>> generalPoints;
    QList<RouteInfoRange> joinedRouteInfo;
    bool joinedRouteInfoComplete = true;
    // SelectedGpxFile uses track segments first and falls back to routes.
    for (const auto &track : document->tracks) {
        const auto trackColor = gpxColor(*track, color);
        for (const auto &segment : track->segments) {
            if (!segment->points.isEmpty()) {
                ++rawNonemptySegments;
                const auto &position = segment->points.first()->position;
                const QGeoCoordinate start(position.latitude, position.longitude);
                if (rawNonemptySegments == 1)
                    firstNonemptyStart = start;
                if (segment->points.size() > 1 && !firstMultiPointStart.isValid())
                    firstMultiPointStart = start;
            }
            const auto previousCount = result.segments.size();
            const auto previousPoints = analysis.coordinates.size();
            appendSegments(result.segments, analysis, segment->points, gpxColor(*segment, trackColor), width);
            QList<int> routePointIndexes;
            if (!segment->points.isEmpty() && routeSegmentIndex < document->routes.size()
                && document->routes.at(routeSegmentIndex)) {
                for (const auto &point : document->routes.at(routeSegmentIndex)->points) {
                    bool ok = false;
                    const int index = point ? point->getValues().value(QStringLiteral("trkpt_idx")).toInt(&ok) : -1;
                    routePointIndexes.append(ok ? index : -1);
                }
            }
            const auto routeInfo = RouteInfoSegments::decode(*segment, routePointIndexes);
            if (routeInfo) {
                for (auto i = previousCount; i < result.segments.size(); ++i)
                    result.segments[i].routeInfo = *routeInfo;
            }
            if (!segment->points.isEmpty())
                ++routeSegmentIndex;
            if (analysis.coordinates.size() > previousPoints) {
                ++nonemptySegments;
                if (joinSegments) {
                    if (!generalPoints.isEmpty()) {
                        const auto &previous = generalPoints.last()->position;
                        const auto &next = segment->points.first()->position;
                        if (previous.latitude != next.latitude || previous.longitude != next.longitude)
                            joinedRouteInfoComplete = false;
                    }
                    if (!routeInfo || routeInfo->isEmpty() || routeInfo->first().firstEdge != 0
                        || routeInfo->last().endEdge != segment->points.size() - 1) {
                        joinedRouteInfoComplete = false;
                    } else {
                        const auto offset = generalPoints.size();
                        for (auto range : *routeInfo) {
                            range.firstEdge += offset;
                            range.endEdge += offset;
                            joinedRouteInfo.append(range);
                        }
                    }
                    generalPoints.append(segment->points);
                }
                if (includeSegmentChoices) {
                    segmentChoices.append(QVariantMap{
                        {QStringLiteral("label"), segment->name.isEmpty()
                            ? tr("Segment %1").arg(segmentIndex + 1) : segment->name},
                        {QStringLiteral("segment"), segmentIndex}});
                }
            }
            if (result.segments.size() > previousCount) {
                choices.append(QVariantMap{
                    {QStringLiteral("label"), segment->name.isEmpty()
                        ? tr("Segment %1").arg(choices.size() + 1) : segment->name},
                    {QStringLiteral("segment"), segmentIndex},
                    {QStringLiteral("route"), -1}});
            }
            ++segmentIndex;
            for (const auto &bundle : segment->routeSegments) {
                const double seconds = bundle->segmentTime.toDouble();
                if (std::isfinite(seconds) && seconds > 0)
                    analysis.expectedSeconds += seconds;
            }
        }
    }
    const auto navigableSegments = choices.size();
    if (!segmentChoices.isEmpty()) {
        const auto revision = QCryptographicHash::hash(snapshot.data(), QCryptographicHash::Sha256).toHex();
        for (auto &entry : segmentChoices) {
            auto choice = entry.toMap();
            choice.insert(QStringLiteral("segmentCount"), segmentIndex);
            choice.insert(QStringLiteral("revision"), revision);
            entry = choice;
        }
    }
    if (!analysis.coordinates.isEmpty())
        result.analysisStart = analysis.coordinates.constFirst();
    result.historyAnalysisStart = rawNonemptySegments > 1 ? firstNonemptyStart : firstMultiPointStart;
    result.canJoinSegments = nonemptySegments > 1;
    result.joinSegments = result.canJoinSegments && joinSegments;
    const bool useRoutes = nonemptySegments == 0;
    if (result.joinSegments) {
        const auto expectedSeconds = analysis.expectedSeconds;
        analysis = {};
        analysis.expectedSeconds = expectedSeconds;
        analysis.collectSamples = chart || intervals;
        result.segments.clear();
        appendSegments(result.segments, analysis, generalPoints, color, width);
        if (joinedRouteInfoComplete)
            for (auto &segment : result.segments)
                segment.routeInfo = joinedRouteInfo;
    }
    if (useRoutes) {
        analysis = {};
        analysis.collectSamples = chart || intervals;
    }
    int routeIndex = 0;
    for (const auto &route : document->routes) {
        if (useRoutes)
            appendSegments(result.segments, analysis, route->points, gpxColor(*route, color), width);
        if (route->points.size() > 1) {
            choices.append(QVariantMap{
                {QStringLiteral("label"), route->name.isEmpty() ? tr("Route %1").arg(routeIndex + 1) : route->name},
                {QStringLiteral("segment"), -1},
                {QStringLiteral("route"), routeIndex}});
        }
        ++routeIndex;
    }
    QVariantList waypoints;
    QList<QGeoCoordinate> waypointCoordinates;
    QVariantMap groupAppearance;
    for (auto group = document->pointsGroups.cbegin(); group != document->pointsGroups.cend(); ++group) {
        if (!group.value())
            continue;
        if (group.value()->hidden)
            result.hiddenWaypointGroups.insert(group.key());
        const auto &style = *group.value();
        groupAppearance.insert(group.key(), QVariantMap{
            {QStringLiteral("color"), style.color == OsmAnd::ColorARGB()
                 ? QString() : QColor::fromRgba(style.color.argb).name(QColor::HexArgb)},
            {QStringLiteral("icon"), style.iconName},
            {QStringLiteral("background"), style.backgroundType}});
    }
    for (int index = 0; index < document->points.size(); ++index) {
        const auto &point = document->points.at(index);
        const auto &position = point->position;
        const QGeoCoordinate coordinate(position.latitude, position.longitude);
        if (coordinate.isValid()) {
            const QPointF location(position.longitude, position.latitude);
            const auto values = point->getValues();
            const auto created = QDateTime::fromString(values.value(creationDate).toString(), Qt::ISODate);
            const auto visited = QDateTime::fromString(values.value(visitedDate).toString(), Qt::ISODate);
            result.waypoints.append({index, point->name, point->type, location, visited.isValid(),
                                     created.isValid() ? created.toMSecsSinceEpoch() : 0,
                                     visited.isValid() ? visited.toMSecsSinceEpoch() : 0});
            waypointCoordinates.append(coordinate);
            waypoints.append(QVariantMap{
                {QStringLiteral("index"), index},
                {QStringLiteral("name"), point->name},
                {QStringLiteral("category"), point->type},
                {QStringLiteral("description"), point->description},
                {QStringLiteral("color"), values.value(QStringLiteral("color")).toString()},
                {QStringLiteral("icon"), values.value(QStringLiteral("icon")).toString()},
                {QStringLiteral("background"), values.value(QStringLiteral("background")).toString()},
                {QStringLiteral("address"), values.value(QStringLiteral("address")).toString()},
                {QStringLiteral("location"), location}});
        }
    }
    result.bounds = QGeoRectangle(analysis.coordinates.isEmpty() ? waypointCoordinates : analysis.coordinates);
    if (!result.segments.isEmpty()) {
        result.start = result.segments.first().points.first();
    } else if (!analysis.coordinates.isEmpty()) {
        const auto &start = analysis.coordinates.first();
        result.start = {start.longitude(), start.latitude()};
    } else if (!result.waypoints.isEmpty()) {
        result.start = result.waypoints.first().location;
    }
    result.activity = TrackActivity::read(file);
    analysis.finishElevationSection();
    result.overview = {
        {QStringLiteral("waypointGroupAppearance"), groupAppearance},
        {QStringLiteral("description"), document->metadata ? document->metadata->description : QString()},
        {QStringLiteral("activity"), TrackActivity::label(result.activity)},
        {QStringLiteral("distance"), analysis.distance},
        {QStringLiteral("duration"), analysis.duration(result.canJoinSegments && !result.joinSegments)},
        {QStringLiteral("filterDuration"), analysis.firstTime.isValid() && analysis.lastTime.isValid()
             ? std::max(qint64(0), analysis.firstTime.msecsTo(analysis.lastTime)) / 1000.0 : 0.0},
        {QStringLiteral("points"), analysis.coordinates.size()},
        {QStringLiteral("hasGpsTrack"), std::any_of(document->tracks.cbegin(), document->tracks.cend(),
             [](const auto &track) {
                 return std::any_of(track->segments.cbegin(), track->segments.cend(),
                     [](const auto &segment) { return !segment->points.isEmpty(); });
             })},
        {QStringLiteral("hasElevation"), std::isfinite(analysis.minElevation)},
        {QStringLiteral("hasSpeed"), analysis.hasSpeed},
        {QStringLiteral("hasCharts"), std::isfinite(analysis.minElevation) || analysis.hasSpeed},
        {QStringLiteral("minElevation"), analysis.minElevation},
        {QStringLiteral("maxElevation"), analysis.maxElevation},
        {QStringLiteral("avgElevation"), analysis.elevation.mean(0)},
        {QStringLiteral("elevationGain"), analysis.elevationGain},
        {QStringLiteral("elevationLoss"), analysis.elevationLoss},
        {QStringLiteral("movingMillis"), analysis.movingMillis},
        {QStringLiteral("maxSpeed"), analysis.trackSpeed.maximum},
        {QStringLiteral("avgSpeed"), analysis.movingMillis > 0
            ? 1000 * analysis.movingDistance / analysis.movingMillis : analysis.trackSpeed.mean()},
        {QStringLiteral("maxSensorSpeed"), analysis.sensorSpeed.maximum},
        {QStringLiteral("avgSensorSpeed"), analysis.sensorSpeed.mean()},
        {QStringLiteral("maxHeartRate"), std::trunc(analysis.heartRate.maximum)},
        {QStringLiteral("avgHeartRate"), analysis.heartRate.mean()},
        {QStringLiteral("maxCadence"), analysis.cadence.maximum},
        {QStringLiteral("avgCadence"), analysis.cadence.mean()},
        {QStringLiteral("maxPower"), std::trunc(analysis.power.maximum)},
        {QStringLiteral("avgPower"), analysis.power.mean()},
        {QStringLiteral("maxTemperature"), std::trunc(analysis.temperature.maximum)},
        {QStringLiteral("avgTemperature"), analysis.temperature.mean()},
        {QStringLiteral("hasTemperature"), analysis.temperature.count > 0},
        {QStringLiteral("filterAvgTemperature"), analysis.filterTemperature.mean()},
        {QStringLiteral("filterMaxTemperature"), std::trunc(analysis.filterTemperature.maximum)},
        {QStringLiteral("hasVehicleMetrics"), analysis.hasVehicleMetrics},
        {QStringLiteral("filterColor"), color
             ? (QColor::fromRgba(color).alpha() == 255
                 ? QColor::fromRgba(color).name(QColor::HexRgb).toUpper()
                 : QColor::fromRgba(color).name(QColor::HexArgb).toUpper()) : QString()},
        {QStringLiteral("filterWidth"), width},
        {QStringLiteral("waypoints"), waypoints},
        {QStringLiteral("segmentChoices"), segmentChoices},
        {QStringLiteral("canJoinSegments"), result.canJoinSegments},
        {QStringLiteral("joinSegments"), result.joinSegments},
        {QStringLiteral("hasMultiplePaths"), choices.size() > 1
            && (navigableSegments > 1 || document->routes.size() > 1)},
        {QStringLiteral("navigationChoices"), choices}};
    if (chart)
        *chart = analysis.chart();
    if (intervals) {
        const auto type = split->value(splitTypeKey).toString();
        *intervals = type == slopeSplit ? analysis.slopeIntervals()
            : analysis.intervals(split->value(splitIntervalKey).toDouble(), type == distanceSplit);
    }
    return result;
}

bool Tracks::canImportGpx(const QString &path)
{
    return hasContent(load(path));
}

void Tracks::refreshDownloadedTrack(const QUrl &file)
{
    if (!file.isLocalFile())
        return;
    const QFileInfo target(file.toLocalFile());
    if (target.absolutePath() != QDir(m_directory).absolutePath()
        || !target.fileName().endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive))
        return;
    const auto name = target.fileName();
    const int row = rowForFile(name);
    if (!target.isFile()) {
        if (row >= 0) {
            const auto backedUp = QFileInfo(QDir(m_directory).filePath(
                QStringLiteral("../maps/backup/") + name)).isFile();
            if (backedUp) {
                beginRemoveRows({}, row, row);
                m_tracks.removeAt(row);
                endRemoveRows();
                emit countChanged();
            } else {
                removeEntry(row);
            }
            emit visibilityChanged();
            emit waypointsChanged();
        }
        return;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const bool joined = row >= 0 ? m_tracks.at(row).joinSegments
                                 : selection.value(QStringLiteral("joinedSegments")).toStringList().contains(name);
    auto track = load(target.absoluteFilePath(), nullptr, nullptr, nullptr, joined);
    if (!hasContent(track))
        return;
    track.file = name;
    if (row >= 0) {
        track.shown = m_tracks.at(row).shown;
        track.appearance = m_tracks.at(row).appearance;
        track.splitOverride = m_tracks.at(row).splitOverride;
        track.gpsFilter = m_tracks.at(row).gpsFilter;
        m_tracks[row] = std::move(track);
        emit dataChanged(index(row), index(row));
        emit visibilityChanged();
        emit waypointsChanged();
    } else {
        track.shown = !selection.value(QStringLiteral("hidden")).toStringList().contains(name);
        track.appearance = selection.value(QStringLiteral("appearance")).toMap().value(name).toMap();
        const auto options = selection.value(QStringLiteral("splits")).toMap().value(name).toMap();
        track.splitOverride = validatedSplitOptions(options.value(splitTypeKey).toString(),
                                                    options.value(splitIntervalKey).toDouble());
        const auto filter = selection.value(QStringLiteral("gpsFilters")).toMap().value(name).toMap();
        if (filter.isEmpty() || gpsFilterOptions(filter))
            track.gpsFilter = filter;
        addTrack(std::move(track));
    }
}

bool Tracks::hasContent(const Track &track)
{
    return track.overview.value(QStringLiteral("hasGpsTrack")).toBool()
        || track.canJoinSegments || !track.segments.isEmpty() || !track.waypoints.isEmpty();
}

bool Tracks::importGpx(const QUrl &file, const QString &destination)
{
    bool ignored = true;
    return importGpxWithSourceTime(file, destination, 0, ignored);
}

bool Tracks::importGpxWithSourceTime(const QUrl &file, const QString &destination, qint64 sourceTime, bool &timeSaved,
                                    QString *importedFile)
{
    const auto source = file.toLocalFile();
    const auto suffix = QFileInfo(source).suffix().toLower();
    const bool convert = suffix == u"kml" || suffix == u"kmz";
    std::optional<QTemporaryDir> converted;
    auto input = source;
    if (convert) {
        const auto document = KmlImport::load(source);
        converted.emplace();
        if (!document || !converted->isValid()) {
            setError(tr("Could not import the KML or KMZ file."));
            return false;
        }
        input = converted->filePath(QFileInfo(source).completeBaseName() + QStringLiteral(".gpx"));
        if (!document->saveTo(input, QStringLiteral("osmlin"))) {
            setError(tr("Could not import the KML or KMZ file."));
            return false;
        }
    }
    auto track = load(input);
    if (!hasContent(track)) {
        setError(tr("The GPX file contains no valid waypoints or track geometry."));
        return false;
    }
    const auto path = folderPath(destination);
    if (path.isEmpty() || !QDir().mkpath(path)) {
        setError(tr("Could not create the tracks directory."));
        return false;
    }
    const QDir folder(path);
    const auto base = QFileInfo(track.file).completeBaseName();
    track.file = base + QStringLiteral(".gpx");
    for (int copy = 2; folder.exists(track.file) || QFileInfo(folder.filePath(track.file)).isSymLink(); ++copy)
        track.file = QStringLiteral("%1 (%2).gpx").arg(base).arg(copy);

    if (!copyGpx(input, folder.filePath(track.file))) {
        setError(tr("Could not copy the GPX file into the tracks directory."));
        return false;
    }

    if (sourceTime > 0) {
        QFile restored(folder.filePath(track.file));
        timeSaved = restored.open(QIODevice::ReadOnly)
            && restored.setFileTime(QDateTime::fromMSecsSinceEpoch(sourceTime), QFileDevice::FileModificationTime);
    }
    track.name = QFileInfo(track.file).completeBaseName();
    track.modified = QFileInfo(folder.filePath(track.file)).lastModified().toMSecsSinceEpoch();
    track.file = childPath(destination, track.file);
    if (importedFile)
        *importedFile = track.file;
    addTrack(std::move(track));
    return true;
}

bool Tracks::exportGpx(const QString &fileName, const QUrl &destination)
{
    return exportGpx(fileName, destination, false);
}

bool Tracks::exportBackupGpx(const QString &fileName, const QUrl &destination)
{
    return exportGpx(fileName, destination, true);
}

bool Tracks::exportGpx(const QString &fileName, const QUrl &destination, bool basicAppearanceInMetadata)
{
    const auto track = std::find_if(m_tracks.cbegin(), m_tracks.cend(), [&fileName](const Track &entry) {
        return entry.file == fileName;
    });
    if (track == m_tracks.cend() || !destination.isLocalFile()) {
        setError(tr("Choose a saved track and a local file."));
        return false;
    }
    const auto source = managedFilePath(track->file);
    const auto target = destination.toLocalFile();
    const auto canonicalTarget = QFileInfo(target).canonicalFilePath();
    if (!canonicalTarget.isEmpty() && canonicalTarget == QFileInfo(source).canonicalFilePath()) {
        setError(tr("Choose a different file for the exported track."));
        return false;
    }
    auto overrides = track->appearance;
    for (auto it = overrides.begin(); it != overrides.end();) {
        const auto imported = track->importedAppearance.value(it.key());
        const bool unchangedColoring = it.key() == QStringLiteral("coloring")
            && imported.toString() == it.value().toString();
        if (imported == it.value() || unchangedColoring)
            it = overrides.erase(it);
        else
            ++it;
    }
    if (basicAppearanceInMetadata) {
        overrides.remove(QStringLiteral("color"));
        overrides.remove(QStringLiteral("width"));
    }
    const bool exported = !source.isEmpty()
        && (overrides.isEmpty() && track->splitOverride.isEmpty()
            ? copyGpx(source, target)
            : exportStyledGpx(source, target, overrides, track->splitOverride));
    if (!exported) {
        setError(tr("Could not export the GPX track."));
        return false;
    }
    setError({});
    return true;
}

QString Tracks::renameTrack(int row, const QString &name)
{
    if (row < 0 || row >= rowCount())
        return {};
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return {};
    }

    const auto file = childPath(parentFolder(m_tracks.at(row).file), stem + QStringLiteral(".gpx"));
    return relocateTrack(row, file) ? stem : QString();
}

bool Tracks::hasMoveConflict(const QString &fileName, const QString &destination) const
{
    const auto candidate = childPath(destination, QFileInfo(fileName).fileName());
    if (candidate == fileName || folderPath(destination).isEmpty())
        return false;
    const QFileInfo target(QDir(m_directory).filePath(candidate));
    return target.exists() || target.isSymLink();
}

bool Tracks::moveTrack(const QString &fileName, const QString &destination, MoveConflict conflict)
{
    const int row = rowForFile(fileName);
    if (row < 0 || folderPath(destination).isEmpty()) {
        setError(tr("Choose an existing track and destination folder."));
        return false;
    }
    const QFileInfo source(fileName);
    auto candidate = childPath(destination, source.fileName());
    if (conflict == DuplicateTrack && hasMoveConflict(fileName, destination)) {
        static const QRegularExpression copySuffix(QStringLiteral(R"( \((\d+)\)$)"));
        auto stem = source.completeBaseName();
        const auto suffix = copySuffix.match(stem);
        unsigned long long copyNumber = 1;
        if (suffix.hasMatch()) {
            bool parsed = false;
            const auto number = suffix.capturedView(1).toULongLong(&parsed);
            if (parsed && number < std::numeric_limits<unsigned long long>::max()) {
                copyNumber = number;
                stem.truncate(suffix.capturedStart());
            }
        }
        const QDir root(m_directory);
        do {
            if (copyNumber == std::numeric_limits<unsigned long long>::max()) {
                setError(tr("Could not find an unused track name."));
                return false;
            }
            const auto duplicate = QStringLiteral("%1 (%2).%3").arg(stem).arg(++copyNumber).arg(source.suffix());
            candidate = childPath(destination, duplicate);
        } while (QFileInfo::exists(root.filePath(candidate)) || QFileInfo(root.filePath(candidate)).isSymLink());
    }
    return relocateTrack(row, candidate, conflict == ReplaceTrack);
}

bool Tracks::relocateTrack(int row, const QString &file, bool replace)
{
    auto &track = m_tracks[row];
    if (track.file == file) {
        setError({});
        return true;
    }
    const QDir folder(m_directory);
    const auto source = managedFilePath(track.file);
    if (source.isEmpty() || folderPath(parentFolder(file)).isEmpty()) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }
    const QFileInfo target(folder.filePath(file));
    const bool replacing = target.exists() && replace && target.isFile() && !target.isSymLink();
    if (!replacing && (target.exists() || target.isSymLink())) {
        setError(tr("A track with that name already exists."));
        return false;
    }

    std::optional<QTemporaryDir> replacementBackup;
    QString backup;
    const int replacedRow = replacing ? rowForFile(file) : -1;
    if (replacing) {
        replacementBackup.emplace(target.dir().filePath(QStringLiteral(".osmlin-replace-XXXXXX")));
        backup = replacementBackup->filePath(target.fileName());
        std::error_code error;
        if (replacementBackup->isValid())
            std::filesystem::create_hard_link(QFile::encodeName(target.absoluteFilePath()).constData(),
                                              QFile::encodeName(backup).constData(), error);
        if (!replacementBackup->isValid() || (error && !copyGpx(target.absoluteFilePath(), backup))) {
            setError(tr("Could not preserve the track being replaced."));
            return false;
        }
    }
    const auto targetPath = target.absoluteFilePath();
    const bool moved = replacing
        ? std::rename(QFile::encodeName(source).constData(), QFile::encodeName(targetPath).constData()) == 0
        : QFile::rename(source, targetPath);
    if (!moved) {
        setError(tr("Could not move the GPX track."));
        return false;
    }

    const auto oldFile = std::exchange(track.file, file);
    track.name = target.completeBaseName();
    if (!replacing && track.shown && track.appearance.isEmpty() && track.splitOverride.isEmpty()
        && track.gpsFilter.isEmpty() && !track.joinSegments)
        setError({});
    else {
        saveSettings(replacedRow);
        if (!m_error.isEmpty()) {
            const bool restoredSource = QFile::rename(targetPath, source);
            if (restoredSource) {
                track.file = oldFile;
                track.name = QFileInfo(source).completeBaseName();
                if (!replacing || QFile::rename(backup, targetPath))
                    return false;
            }
            if (replacing) {
                replacementBackup->setAutoRemove(false);
                setError(tr("Could not save track settings. The previous track is preserved at %1.").arg(backup));
                if (restoredSource) {
                    if (replacedRow >= 0)
                        removeEntry(replacedRow);
                    emit visibilityChanged();
                    return false;
                }
            }
        }
    }
    if (replacedRow >= 0)
        removeEntry(replacedRow);
    const auto movedIndex = index(rowForFile(file));
    if (movedIndex.isValid())
        emit dataChanged(movedIndex, movedIndex);
    emit tracksRelocated({{oldFile, file}});
    if (replacing)
        emit visibilityChanged();
    return true;
}

bool Tracks::removeTrack(int row)
{
    if (row < 0 || row >= rowCount())
        return false;
    const auto &track = m_tracks.at(row);
    const auto path = managedFilePath(track.file);
    if (path.isEmpty() || !QFile::remove(path)) {
        setError(tr("Could not delete the GPX track."));
        return false;
    }

    const bool shown = track.shown;
    const bool hasSettings = !shown || !track.appearance.isEmpty() || !track.splitOverride.isEmpty()
        || track.joinSegments || !track.gpsFilter.isEmpty();
    removeEntry(row);
    if (hasSettings)
        saveSettings();
    else
        setError({});
    if (shown)
        emit visibilityChanged();
    return true;
}

bool Tracks::removeTrackFile(const QString &fileName)
{
    const int row = rowForFile(fileName);
    if (row < 0) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }
    return removeTrack(row);
}

void Tracks::removeEntry(int row)
{
    const auto fileName = m_tracks.at(row).file;
    beginRemoveRows({}, row, row);
    m_tracks.removeAt(row);
    endRemoveRows();
    emit countChanged();
    emit trackRemoved(fileName);
}

bool Tracks::saveRecording(const OsmAnd::GpxDocument &document, const QString &fileName,
                           const QList<QPair<QString, QString>> &rawLinks)
{
    const auto path = QDir(m_directory).filePath(fileName);
    if (rawLinks.isEmpty()) {
        if (!writeGpx(document, path))
            return false;
    } else {
        QByteArray xml;
        QBuffer buffer(&xml);
        if (!buffer.open(QIODevice::WriteOnly)
            || !document.saveTo(buffer, path, QStringLiteral("osmlin"))) {
            setError(tr("Could not save the GPX track."));
            return false;
        }
        buffer.close();
        for (const auto &[marker, raw] : rawLinks) {
            QString escaped;
            QXmlStreamWriter writer(&escaped);
            writer.writeStartElement(QStringLiteral("x"));
            writer.writeAttribute(QStringLiteral("href"), raw);
            writer.writeEndElement();
            const auto first = escaped.indexOf(u'"');
            const auto last = escaped.lastIndexOf(u'"');
            const auto key = QByteArray(" href=\"") + marker.toUtf8() + '"';
            const auto offset = xml.indexOf(key);
            if (writer.hasError() || first < 0 || last <= first || offset < 0
                || xml.indexOf(key, offset + key.size()) >= 0) {
                setError(tr("Could not save the GPX track."));
                return false;
            }
            auto attribute = escaped.mid(first + 1, last - first - 1);
            // XML parsers normalize literal attribute whitespace; character
            // references are needed to retain the original waypoint name.
            attribute.replace(u'\t', QStringLiteral("&#9;"));
            attribute.replace(u'\n', QStringLiteral("&#10;"));
            attribute.replace(u'\r', QStringLiteral("&#13;"));
            xml.replace(offset, key.size(), QByteArray(" href=\"") + attribute.toUtf8() + '"');
        }
        QXmlStreamReader reader(xml);
        while (!reader.atEnd())
            reader.readNext();
        if (reader.hasError() || !QDir().mkpath(m_directory)) {
            setError(tr("Could not save the GPX track."));
            return false;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(xml) != xml.size() || !file.commit()) {
            setError(tr("Could not save the GPX track."));
            return false;
        }
    }
    const int existing = rowForFile(fileName);
    const bool joined = existing >= 0 && m_tracks.at(existing).joinSegments;
    auto track = load(path, nullptr, nullptr, nullptr, joined);
    if (!hasContent(track)) {
        setError(tr("Could not read the recorded GPX track."));
        return false;
    }
    // A restart after publishing the GPX can leave the SQLite draft pending.
    if (existing >= 0) {
        const int row = existing;
        track.shown = m_tracks.at(row).shown;
        track.appearance = m_tracks.at(row).appearance;
        track.splitOverride = m_tracks.at(row).splitOverride;
        track.gpsFilter = m_tracks.at(row).gpsFilter;
        m_tracks[row] = std::move(track);
        emit dataChanged(index(row), index(row));
        emit visibilityChanged();
        emit waypointsChanged();
        setError({});
        return true;
    }
    addTrack(std::move(track));
    return true;
}

QString Tracks::suggestedRouteName() const
{
    const QDir folder(m_directory);
    const auto base = QLocale::c().toString(QDate::currentDate(), QStringLiteral("ddd dd MMM yyyy"));
    QString name = base;
    for (int copy = 1; folder.exists(name + QStringLiteral(".gpx")); ++copy)
        name = QStringLiteral("%1_%2").arg(base).arg(copy);
    return name;
}

QString Tracks::name(int row) const
{
    return row >= 0 && row < rowCount() ? m_tracks.at(row).name : QString();
}

bool Tracks::saveRoute(const OsmAnd::GpxDocument &route, const QString &name, bool shown)
{
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return false;
    }

    const auto path = QDir(m_directory).filePath(stem + QStringLiteral(".gpx"));
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink()) {
        setError(tr("A track with that name already exists."));
        return false;
    }

    Gpx document;
    document.version = route.version;
    document.creator = route.creator;
    document.attributes = route.attributes;
    document.extensions = route.extensions;
    document.networkRouteKeyTags = route.networkRouteKeyTags;
    document.metadata = route.metadata;
    if (!document.metadata)
        document.metadata = std::make_shared<Gpx::Metadata>();
    document.points = route.points;
    document.pointsGroups = route.pointsGroups;
    document.routes = route.routes;
    for (const auto &source : route.tracks) {
        auto track = std::make_shared<Gpx::Track>();
        track->name = stem;
        track->description = source->description;
        track->attributes = source->attributes;
        track->extensions = source->extensions;
        track->segments = source->segments;
        document.tracks.append(track);
    }
    if (!QDir().mkpath(m_directory)) {
        setError(tr("Could not create the tracks directory."));
        return false;
    }
    QTemporaryFile staging(QDir(m_directory).filePath(QStringLiteral(".osmlin-route-XXXXXX")));
    if (!staging.open() || !document.saveTo(staging, path, QStringLiteral("osmlin"))
        || !staging.flush() || load(staging.fileName()).segments.isEmpty()) {
        setError(tr("Could not save the GPX track."));
        return false;
    }
    if (!renameWithoutReplacement(staging.fileName(), path)) {
        setError(tr("Could not save the GPX track; the destination may already exist."));
        return false;
    }

    auto track = load(path);
    if (track.segments.isEmpty()) {
        setError(tr("Could not read the saved GPX route."));
        return false;
    }
    track.shown = shown;
    addTrack(std::move(track));
    if (!shown)
        saveSettings();
    return true;
}

int Tracks::saveWaypoints(OsmAnd::GpxDocument &document, const QString &name)
{
    if (document.points.isEmpty()) {
        setError(tr("There are no waypoints to save."));
        return -1;
    }
    return saveGeneratedTrack(document, name);
}

int Tracks::saveGeneratedTrack(OsmAnd::GpxDocument &document, const QString &name)
{
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return -1;
    }
    if (document.points.isEmpty() && document.tracks.isEmpty()) {
        setError(tr("There is no GPX content to save."));
        return -1;
    }

    const QDir folder(m_directory);
    auto fileName = stem + QStringLiteral(".gpx");
    for (int copy = 2; QFileInfo::exists(folder.filePath(fileName))
         || QFileInfo(folder.filePath(fileName)).isSymLink(); ++copy) {
        fileName = QStringLiteral("%1 (%2).gpx").arg(stem).arg(copy);
    }
    document.metadata = std::make_shared<Gpx::Metadata>();
    document.metadata->name = QFileInfo(fileName).completeBaseName();
    const auto path = folder.filePath(fileName);
    if (!writeGpx(document, path))
        return -1;

    auto track = load(path);
    if (!hasContent(track)) {
        setError(tr("Could not read the saved GPX track."));
        return -1;
    }
    const int row = rowCount();
    addTrack(std::move(track));
    return row;
}

bool Tracks::writeGpx(const OsmAnd::GpxDocument &document, const QString &path)
{
    if (!QDir().mkpath(m_directory)) {
        setError(tr("Could not create the tracks directory."));
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !document.saveTo(file, path, QStringLiteral("osmlin"))
        || !file.commit()) {
        setError(tr("Could not save the GPX track."));
        return false;
    }
    return true;
}

void Tracks::addTrack(Track track)
{
    beginInsertRows({}, rowCount(), rowCount());
    m_tracks.append(std::move(track));
    endInsertRows();
    emit countChanged();
    setError({});
    emit visibilityChanged();
}

bool Tracks::setShown(int row, bool shown)
{
    if (row < 0 || row >= rowCount())
        return false;
    auto files = shownFiles();
    const auto &file = m_tracks.at(row).file;
    if (shown && !m_tracks.at(row).shown)
        files.append(file);
    if (!shown)
        files.removeOne(file);
    return setShownFiles(files);
}

bool Tracks::showFiles(const QStringList &files)
{
    return setShownFiles(shownFiles() + files);
}

bool Tracks::toggleAllShown()
{
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const auto shown = shownFiles();
    if (!shown.isEmpty()) {
        const auto previous = selection.value(QStringLiteral("quickActionBackup"));
        selection.setValue(QStringLiteral("quickActionBackup"), shown);
        selection.sync();
        if (selection.status() != QSettings::NoError) {
            setError(tr("Could not save track settings."));
            return false;
        }
        if (setShownFiles({}))
            return true;
        if (previous.isValid())
            selection.setValue(QStringLiteral("quickActionBackup"), previous);
        else
            selection.remove(QStringLiteral("quickActionBackup"));
        selection.sync();
        return false;
    }
    QStringList restored;
    for (const auto &file : selection.value(QStringLiteral("quickActionBackup")).toStringList()) {
        if (rowForFile(file) >= 0 && QFileInfo(QDir(m_directory).filePath(file)).isFile())
            restored.append(file);
    }
    if (!setShownFiles(restored))
        return false;
    selection.remove(QStringLiteral("quickActionBackup"));
    selection.sync();
    return selection.status() == QSettings::NoError;
}

bool Tracks::setShownFiles(const QStringList &files)
{
    auto requested = QSet<QString>(files.cbegin(), files.cend());
    QStringList hidden;
    QList<int> changedRows;
    for (int row = 0; row < rowCount(); ++row) {
        const auto &track = m_tracks.at(row);
        const bool shown = requested.remove(track.file);
        if (!shown)
            hidden.append(track.file);
        if (track.shown != shown)
            changedRows.append(row);
    }
    if (!requested.isEmpty()) {
        setError(tr("Some of the selected tracks are no longer available."));
        return false;
    }
    if (changedRows.isEmpty()) {
        setError({});
        return true;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const QDir backup(QDir(m_directory).filePath(QStringLiteral("../maps/backup")));
    const auto oldHidden = selection.value(QStringLiteral("hidden")).toStringList();
    for (const auto &name : backup.entryList({QStringLiteral("*.gpx")}, QDir::Files))
        if (rowForFile(name) < 0 && oldHidden.contains(name))
            hidden.append(name);
    selection.setValue(QStringLiteral("hidden"), hidden);
    selection.sync();
    if (selection.status() != QSettings::NoError) {
        setError(tr("Could not save track settings."));
        return false;
    }
    for (const auto row : changedRows)
        m_tracks[row].shown = !m_tracks.at(row).shown;
    emit dataChanged(index(changedRows.first()), index(changedRows.last()), {Shown});
    emit visibilityChanged();
    setError({});
    return true;
}

void Tracks::saveSettings(int excludedRow)
{
    QStringList hidden;
    QStringList joined;
    QVariantMap appearance;
    QVariantMap splits;
    QVariantMap gpsFilters;
    for (int row = 0; row < rowCount(); ++row) {
        if (row == excludedRow)
            continue;
        const auto &track = m_tracks.at(row);
        if (!track.shown)
            hidden.append(track.file);
        if (track.joinSegments)
            joined.append(track.file);
        if (!track.appearance.isEmpty())
            appearance.insert(track.file, track.appearance);
        if (!track.splitOverride.isEmpty())
            splits.insert(track.file, track.splitOverride);
        if (!track.gpsFilter.isEmpty())
            gpsFilters.insert(track.file, track.gpsFilter);
    }
    const QDir folder(m_directory);
    const auto settingsPath = folder.filePath(QStringLiteral("selection.ini"));
    QTemporaryFile staging(folder.filePath(QStringLiteral(".osmlin-settings-XXXXXX")));
    if (!staging.open()) {
        setError(tr("Could not save track settings."));
        return;
    }
    QFile existing(settingsPath);
    if (QFileInfo::exists(settingsPath)) {
        if (!existing.open(QIODevice::ReadOnly)) {
            setError(tr("Could not save track settings."));
            return;
        }
        const auto bytes = existing.readAll();
        if (existing.error() != QFileDevice::NoError || staging.write(bytes) != bytes.size() || !staging.flush()) {
            setError(tr("Could not save track settings."));
            return;
        }
    }
    const auto stagingPath = staging.fileName();
    staging.close();
    QSettings selection(stagingPath, QSettings::IniFormat);
    // A downloaded track in the offline backup is temporarily absent from this
    // model. Preserve its settings when another track changes in the meantime.
    const QDir backup(folder.filePath(QStringLiteral("../maps/backup")));
    const auto backedUp = backup.entryList({QStringLiteral("*.gpx")}, QDir::Files);
    for (const auto &name : backedUp) {
        if (rowForFile(name) >= 0)
            continue;
        if (selection.value(QStringLiteral("hidden")).toStringList().contains(name))
            hidden.append(name);
        if (selection.value(QStringLiteral("joinedSegments")).toStringList().contains(name))
            joined.append(name);
        const auto oldAppearance = selection.value(QStringLiteral("appearance")).toMap();
        const auto oldSplits = selection.value(QStringLiteral("splits")).toMap();
        const auto oldGpsFilters = selection.value(QStringLiteral("gpsFilters")).toMap();
        if (oldAppearance.contains(name))
            appearance.insert(name, oldAppearance.value(name));
        if (oldSplits.contains(name))
            splits.insert(name, oldSplits.value(name));
        if (oldGpsFilters.contains(name))
            gpsFilters.insert(name, oldGpsFilters.value(name));
    }
    selection.setValue(QStringLiteral("hidden"), hidden);
    selection.setValue(QStringLiteral("appearance"), appearance);
    selection.setValue(QStringLiteral("splits"), splits);
    selection.setValue(QStringLiteral("gpsFilters"), gpsFilters);
    selection.setValue(QStringLiteral("joinedSegments"), joined);
    QVariantMap folderSortModes;
    const auto sortEnum = QMetaEnum::fromType<SortMode>();
    for (auto it = m_folderSortModes.cbegin(); it != m_folderSortModes.cend(); ++it)
        folderSortModes.insert(it.key(), QString::fromLatin1(sortEnum.valueToKey(it.value())));
    selection.setValue(QStringLiteral("folderSortModes"), folderSortModes);
    selection.sync();
    if (selection.status() != QSettings::NoError || !copyGpx(stagingPath, settingsPath)) {
        setError(tr("Could not save track settings."));
        return;
    }
    setError({});
}

void Tracks::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}
