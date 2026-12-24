#include <OsmAndCore/GpxDocument.h>

#include "NavigationRecovery.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QGeoCoordinate>

namespace NavigationRecovery {

std::optional<QVariantMap> serialize(const SavedNavigation &state)
{
    QVariantMap saved{{QStringLiteral("profile"), state.profile},
                      {QStringLiteral("paused"), state.paused}};
    if (state.followingTrack) {
        if (state.trackFile.isEmpty())
            return std::nullopt;
        saved.insert(QStringLiteral("track"), state.trackFile);
        if (!state.destination && state.trackDestination)
            saved.insert(QStringLiteral("destination"), *state.trackDestination);
        saved.insert(QStringLiteral("segment"), state.segment);
        saved.insert(QStringLiteral("route"), state.route);
        saved.insert(QStringLiteral("reverse"), state.reverse);
        saved.insert(QStringLiteral("fromBeginning"), state.fromBeginning);
        saved.insert(QStringLiteral("routeConnections"), state.routeConnections);
        saved.insert(QStringLiteral("connectRoutePointsStraight"), state.connectRoutePointsStraight);
        if (state.remaining)
            saved.insert(QStringLiteral("remaining"), *state.remaining);
    } else if (!state.destination) {
        return std::nullopt;
    }
    if (state.destination) {
        saved.insert(QStringLiteral("destination"), *state.destination);
        if (state.followingTrack)
            saved.insert(QStringLiteral("trackTargets"), true);
        QVariantList stops;
        for (const auto &stop : state.stops)
            stops.append(stop);
        saved.insert(QStringLiteral("stops"), stops);
    }
    return saved;
}

void Session::load(bool pending)
{
    m_pending = pending;
    m_blocked = false;
    m_requested = false;
}

void Session::remember(Tracks *tracks, const QGeoPositionInfo &fix)
{
    m_tracks = tracks;
    m_fix = fix;
}

bool Session::acceptAssessment(const QString &problem, bool blocked, const std::function<bool()> &notify)
{
    if (m_problem != problem) {
        m_problem = problem;
        if (!notify())
            return false;
    }
    if (!problem.isEmpty()) {
        m_blocked |= blocked;
        m_requested = false;
        return false;
    }
    if (m_blocked && !m_requested)
        return false;
    m_pending = false;
    m_requested = false;
    m_blocked = false;
    return notify();
}

bool Session::requestResume()
{
    if (!m_pending)
        return false;
    m_requested = true;
    return true;
}

void Session::calculationFailed(const QString &problem)
{
    m_pending = true;
    m_requested = false;
    m_blocked = true;
    m_problem = problem;
}

void Session::cancel()
{
    m_pending = false;
    m_requested = false;
    m_blocked = false;
    m_problem.clear();
}

Assessment assess(const QVariantMap &saved, Tracks *tracks, const QGeoPositionInfo &fix, bool hasMaps)
{
    const auto profile = saved.value(QStringLiteral("profile")).toString();
    const auto file = saved.value(QStringLiteral("track")).toString();
    const auto destination = saved.value(QStringLiteral("destination"));
    const auto validPoint = [](const QVariant &value) {
        if (!value.canConvert<QPointF>())
            return false;
        const auto point = value.toPointF();
        return QGeoCoordinate(point.y(), point.x()).isValid();
    };
    bool valid = RouteProvider::supportsProfile(profile) && profile != RouteProvider::transitProfile;
    if (!file.isEmpty()) {
        bool segmentOk = false, routeOk = false;
        const int segment = saved.value(QStringLiteral("segment")).toInt(&segmentOk);
        const int route = saved.value(QStringLiteral("route")).toInt(&routeOk);
        valid = valid && segmentOk && routeOk && segment >= -1 && route >= -1;
    }
    if (file.isEmpty() || saved.value(QStringLiteral("trackTargets")).toBool()) {
        valid = valid && validPoint(destination);
        for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
            valid = valid && validPoint(stop);
    }
    auto document = !file.isEmpty() && tracks ? tracks->documentForFile(file) : nullptr;
    const bool canRestoreDestination = validPoint(destination);
    if (!valid)
        return {Problem::Invalid, true, std::move(document)};
    if (!file.isEmpty() && !document && !canRestoreDestination)
        return {Problem::TrackUnavailable, true, std::move(document)};
    if (!fix.isValid())
        return {Problem::WaitingForLocation, false, std::move(document)};

    if (document && canRestoreDestination) {
        const int segment = saved.value(QStringLiteral("segment")).toInt();
        const int route = saved.value(QStringLiteral("route")).toInt();
        qsizetype selectedPoints = 0;
        if (route >= 0) {
            if (route < document->routes.size())
                selectedPoints = document->routes.at(route)->points.size();
        } else {
            int index = 0;
            for (const auto &track : document->tracks) {
                for (const auto &entry : track->segments) {
                    if (segment < 0 || segment == index)
                        selectedPoints += entry->points.size();
                    ++index;
                }
            }
            if (segment < 0 && selectedPoints == 0) {
                for (const auto &entry : document->routes)
                    selectedPoints += entry->points.size();
            }
        }
        // A removed selection falls back just like a missing file.
        if (selectedPoints < 2)
            document.reset();
    }
    if (!file.isEmpty() && !document && !canRestoreDestination)
        return {Problem::TrackCannotOpen, true, std::move(document)};
    if (!document && RouteProvider::usesOfflineRouter(profile) && !hasMaps)
        return {Problem::OfflineMapsUnavailable, true, std::move(document)};
    return {Problem::None, false, std::move(document)};
}

}
