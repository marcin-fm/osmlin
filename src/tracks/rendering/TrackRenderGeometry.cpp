#include <OsmAndCore/QtExtensions.h>

#include "TrackRenderGeometry.h"
#include "tracks/analysis/TrackAnalysis.h"
#include <OsmAndCore/Utilities.h>
#include <cmath>

using Gpx = OsmAnd::GpxDocument;

namespace TrackRenderGeometry {
quint32 gpxColor(const OsmAnd::GpxExtensions &extensions, quint32 fallback)
{
    const auto value = extensions.getValues().value(QStringLiteral("color")).toString();
    return OsmAnd::Utilities::parseColor(value, OsmAnd::ColorARGB(fallback)).argb;
}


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
