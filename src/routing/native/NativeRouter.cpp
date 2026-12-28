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
#include <unistd.h>

namespace {
enum class Operation : quint8 { Road, Speed, Calculate };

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
