#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>

#include "NativeRouter.h"
#include "NativeProcess.h"
#include "NativeRouteData.h"
#include "routing/plugins/PluginRouterRegistry.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <unistd.h>

namespace {
enum class Operation : quint8 { Road, Speed, Calculate, Measure };

void writeHeader(QDataStream &out, Operation operation, const QList<QUrl> &maps, const QString &profile)
{
    out << operation << maps << profile;
    const auto plugin = PluginRouterRegistry::findPluginRouter(profile);
    out << bool(plugin);
    if (plugin)
        out << plugin->fileName << plugin->xml;
}

QByteArray request(Operation operation, const QList<QUrl> &maps, const QString &profile,
                   const QPointF &point, const RouteProvider::WorkerProgress &progress)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    writeHeader(out, operation, maps, profile);
    out << point;
    if (out.status() != QDataStream::Ok)
        return {};
    return NativeProcess::run({QStringLiteral("--native-router")}, bytes, progress->cancelled)
        .value_or(QByteArray());
}

bool measureRequest(QDataStream &in, QDataStream &out, const QList<QUrl> &maps, const QString &profile)
{
    QList<QPointF> points;
    bool approximate = false;
    double distance = 0;
    float offset = 0, scale = 1;
    in >> points >> approximate >> distance >> offset >> scale;
    const auto options = NativeRouteData::readOptions(in);
    if (in.status() || !in.atEnd() || points.size() < 2)
        return false;
    auto progress = std::make_shared<RouteProvider::ApproximationProgress>();
    progress->segmentOffset = offset;
    progress->segmentScale = scale;
    auto *pipe = static_cast<QFile *>(out.device());
    progress->publish = [pipe, last = -1](float value) mutable {
        if (!std::isfinite(value))
            return;
        const int percent = qRound(std::clamp(value, 0.f, 1.f) * 100);
        if (last != percent) {
            pipe->putChar(char(percent));
            pipe->flush();
            last = percent;
        }
    };
    const auto result = approximate
        ? RouteProvider::approximateTrack(maps, points, profile, distance, options, progress)
        : RouteProvider::snapMeasurementLeg(maps, points.first(), points.last(), profile, options, progress);
    out << quint8(255);
    NativeRouteData::writeRoute(out, result);
    NativeRouteData::writeGeometry(out, result);
    return out.status() == QDataStream::Ok;
}

bool dispatch(QDataStream &in, QDataStream &out)
{
    Operation operation;
    QList<QUrl> maps;
    QString profile;
    bool plugin = false;
    in >> operation >> maps >> profile >> plugin;
    if (plugin) {
        QString file;
        QByteArray xml;
        in >> file >> xml;
        if (!profile.startsWith(QStringLiteral("plugin:")) || !profile.contains(u'/'))
            return false;
        const auto owner = profile.section(u'/', 0, 0).sliced(QStringLiteral("plugin:").size());
        RouteProvider::setPluginRouters(owner, {{file, xml}});
    }
    if (operation == Operation::Measure)
        return measureRequest(in, out, maps, profile);
    QPointF point;
    in >> point;
    if (operation == Operation::Calculate) {
        QPointF end;
        QList<QPointF> stops;
        in >> end >> stops;
        const auto options = NativeRouteData::readOptions(in);
        const auto walking = NativeRouteData::readOptions(in);
        if (in.status() != QDataStream::Ok || !in.atEnd())
            return false;
        const auto route = RouteProvider::calculate(maps, point, end, profile, stops, options, walking);
        NativeRouteData::writeRoute(out, route);
        return out.status() == QDataStream::Ok;
    }
    if (in.status() != QDataStream::Ok || !in.atEnd())
        return false;
    switch (operation) {
    case Operation::Road: {
        const auto result = RouteProvider::nearbyRoad(maps, point, profile);
        out << bool(result);
        if (result)
            out << result->id << result->location << result->name;
        break;
    }
    case Operation::Speed: {
        const auto result = RouteProvider::nearbyRoadSpeed(maps, point, profile);
        out << result.points << result.forwardBearing << result.forward << result.backward;
        break;
    }
    default:
        return false;
    }
    return out.status() == QDataStream::Ok;
}
}

RouteProvider::Route NativeRouter::measure(
    const QList<QUrl> &maps, const QList<QPointF> &points, const QString &profile,
    std::optional<double> distance, const RouteProvider::Options &options,
    const RouteProvider::WorkerProgress &progress)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    writeHeader(out, Operation::Measure, maps, profile);
    out << points << bool(distance) << distance.value_or(0) << progress->segmentOffset.load()
        << progress->segmentScale.load();
    NativeRouteData::writeOptions(out, options);
    if (!out.status()) {
        const auto reply = NativeProcess::run({QStringLiteral("--native-router")}, bytes,
                                               progress->cancelled, {}, &progress->fraction);
        if (reply) {
            QDataStream in(*reply);
            auto result = NativeRouteData::readRoute(in);
            NativeRouteData::readGeometry(in, result);
            if (!in.status() && in.atEnd())
                return result;
        }
    }
    RouteProvider::Route failed;
    if (!progress->cancelled)
        failed.error = QObject::tr("Route calculation failed.");
    else
        failed.error = distance ? QCoreApplication::translate("RouteProvider", "Track approximation cancelled.")
                                : QCoreApplication::translate("RouteProvider", "Route calculation cancelled.");
    return failed;
}

RouteProvider::Route NativeRouter::calculate(
    const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
    const QString &profile, const QList<QPointF> &stops, const RouteProvider::Options &options,
    const RouteProvider::Options &walkingOptions)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    writeHeader(out, Operation::Calculate, maps, profile);
    out << start << end << stops;
    NativeRouteData::writeOptions(out, options);
    NativeRouteData::writeOptions(out, walkingOptions);
    std::optional<QByteArray> reply;
    if (!out.status())
        reply = NativeProcess::run({QStringLiteral("--native-router")}, bytes, options.progress->cancelled);
    return calculationReply(reply, options.progress->cancelled);
}

RouteProvider::Route NativeRouter::calculationReply(const std::optional<QByteArray> &reply, bool cancelled)
{
    if (reply && !cancelled) {
        QDataStream in(*reply);
        auto result = NativeRouteData::readRoute(in);
        if (!in.status() && in.atEnd())
            return result;
    }
    RouteProvider::Route failed;
    failed.error = cancelled ? QCoreApplication::translate("RouteProvider", "Route calculation cancelled.")
                             : QObject::tr("Route calculation failed.");
    return failed;
}

int NativeRouter::serve(int argc, char **argv, const QString &bundle)
{
    // Reserve the reply pipe before native libraries can write diagnostics.
    QFile pipe;
    if (!pipe.open(::dup(STDOUT_FILENO), QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)
        || ::dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
        return 1;
    QCoreApplication app(argc, argv);
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly))
        return 1;
    const auto bytes = input.readAll();
    QDataStream in(bytes);
    QDataStream out(&pipe);
    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        QCoreApplication::applicationDirPath() + bundle);
    if (!resources || !OsmAnd::InitializeCore(resources))
        return 1;
    const bool success = dispatch(in, out);
    OsmAnd::ReleaseCore();
    return success && pipe.flush() ? 0 : 1;
}

std::optional<RouteProvider::Road> NativeRouter::road(
    const QList<QUrl> &maps, const QPointF &point, const QString &profile,
    const RouteProvider::WorkerProgress &progress)
{
    QDataStream in(request(Operation::Road, maps, profile, point, progress));
    bool found = false;
    in >> found;
    if (!found)
        return {};
    RouteProvider::Road result;
    in >> result.id >> result.location >> result.name;
    if (in.status() != QDataStream::Ok || !in.atEnd())
        return {};
    return result;
}

RouteProvider::RoadSpeed NativeRouter::speed(
    const QList<QUrl> &maps, const QPointF &point, const QString &profile,
    const RouteProvider::WorkerProgress &progress)
{
    QDataStream in(request(Operation::Speed, maps, profile, point, progress));
    RouteProvider::RoadSpeed result;
    in >> result.points >> result.forwardBearing >> result.forward >> result.backward;
    if (in.status() != QDataStream::Ok || !in.atEnd())
        return {};
    return result;
}
