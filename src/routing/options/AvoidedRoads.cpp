#include "routing/RoutePlanner.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <limits>
#include <utility>

QVariantList RoutePlanner::avoidedRoads() const
{
    QVariantList rows;
    const auto options = m_routingOptions.constFind(m_profile);
    if (options == m_routingOptions.cend())
        return rows;
    for (const auto &road : options->avoidedRoads) {
        rows.append(QVariantMap{
            {QStringLiteral("name"), road.name.isEmpty() ? tr("Unnamed road") : road.name},
            {QStringLiteral("location"), road.location}
        });
    }
    return rows;
}

bool RoutePlanner::canAvoidRoad() const
{
    return !m_maps.isEmpty() && !m_guiding && !m_guidancePaused && !m_roadLookupPending && usesOfflineRouter();
}

void RoutePlanner::avoidRoad(const QPointF &point, double routeSearchRadius)
{
    if (m_changingAvoidedRoads || m_completingRoadLookup || !canAvoidRoad()
        || !QGeoCoordinate(point.y(), point.x()).isValid())
        return;
    if (const auto road = RouteProvider::roadOnRoute(m_route, point, routeSearchRadius)) {
        addAvoidedRoad(*road);
        return;
    }
    m_discardRoadLookup = false;
    m_roadLookupPending = true;
    emit canAvoidRoadChanged();
    m_roadLookup.setFuture(QtConcurrent::run(RouteProvider::nearbyRoad, m_maps, point, m_profile));
}

void RoutePlanner::addAvoidedRoad(const RouteProvider::Road &road)
{
    if (m_changingAvoidedRoads)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto &roads = m_routingOptions[m_profile].avoidedRoads;
    if (std::any_of(roads.cbegin(), roads.cend(), [&road](const auto &item) { return item.id == road.id; })) {
        emit roadAvoidanceFailed(tr("This road is already avoided for this profile."));
        return;
    }
    roads.append(road);
    saveAvoidedRoads();
}

void RoutePlanner::removeAvoidedRoad(int index)
{
    if (m_changingAvoidedRoads || m_completingRoadLookup)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto options = m_routingOptions.find(m_profile);
    if (m_guiding || m_guidancePaused || options == m_routingOptions.end() || index < 0 || index >= options->avoidedRoads.size())
        return;
    options->avoidedRoads.removeAt(index);
    saveAvoidedRoads();
}

void RoutePlanner::saveAvoidedRoads()
{
    if (m_settings) {
        QVariantList rows;
        for (const auto &road : std::as_const(m_routingOptions[m_profile].avoidedRoads)) {
            rows.append(QVariantMap{
                {QStringLiteral("id"), road.id},
                {QStringLiteral("location"), road.location},
                {QStringLiteral("name"), road.name}
            });
        }
        m_settings->setValue(QStringLiteral("routing/avoidedRoads/") + m_profile, rows);
    }
    emit avoidedRoadsChanged();
    if (m_state == Ready || m_state == Failed || m_state == Calculating)
        calculate();
}

QJsonArray RoutePlanner::avoidedRoadsForBackup() const
{
    QJsonArray result;
    for (auto it = m_routingOptions.cbegin(); it != m_routingOptions.cend(); ++it) {
        for (const auto &road : it->avoidedRoads)
            result.append(QJsonObject{{"latitude", road.location.y()}, {"longitude", road.location.x()},
                                      {"name", road.name}, {"appModeKey", it.key()}, {"roadId", road.id}});
    }
    return result;
}

bool RoutePlanner::planAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error,
                                    AvoidedRoadsPlan &plan) const
{
    if (QThread::currentThread() != thread()) {
        error = tr("Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (!m_settings || m_guiding || m_guidancePaused || m_roadLookupPending || m_completingRoadLookup) {
        error = tr("Avoided roads cannot be restored while navigation or a road lookup is active, or settings are unavailable.");
        return false;
    }
    QSet<QString> seen;
    for (const auto &value : items) {
        const auto row = value.toObject();
        const auto lat = row.value("latitude"), lon = row.value("longitude"), idValue = row.value("roadId");
        const auto mode = row.value("appModeKey"), name = row.value("name"), direction = row.value("direction");
        const auto id = idValue.toInteger(std::numeric_limits<qint64>::min());
        if (!value.isObject() || !lat.isDouble() || !lon.isDouble() || !idValue.isDouble()
            || id == std::numeric_limits<qint64>::min() || idValue.toDouble() != double(id)
            || !mode.isString() || mode.toString().isEmpty() || !name.isString()
            || (!direction.isUndefined() && !direction.isDouble())
            || !QGeoCoordinate(lat.toDouble(), lon.toDouble()).isValid()) {
            error = tr("The backup contains an invalid avoided road.");
            return false;
        }
        const auto profile = mode.toString();
        if (!RouteProvider::usesOfflineRouter(profile) || profile.contains(u'/')) {
            unsupported.append(tr("avoided roads profile: %1").arg(profile));
            continue;
        }
        if (!direction.isUndefined()) {
            unsupported.append(tr("directional avoided roads"));
            continue;
        }
        static const QSet<QString> supportedFields{QStringLiteral("latitude"), QStringLiteral("longitude"),
            QStringLiteral("roadId"), QStringLiteral("name"), QStringLiteral("appModeKey"), QStringLiteral("direction")};
        for (auto field = row.constBegin(); field != row.constEnd(); ++field) {
            if (!supportedFields.contains(field.key()))
                unsupported.append(tr("avoided roads field: %1").arg(field.key()));
        }
        const auto key = profile + u':' + QString::number(id);
        const auto existing = m_routingOptions.value(profile).avoidedRoads;
        if (seen.contains(key) || std::any_of(existing.cbegin(), existing.cend(), [id](const auto &road) { return road.id == id; })) {
            error = tr("The backup contains an avoided road that conflicts with an existing road.");
            return false;
        }
        seen.insert(key);
        plan.additions[profile].append({id, QPointF(lon.toDouble(), lat.toDouble()), name.toString()});
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it) {
        auto roads = m_routingOptions.value(it.key()).avoidedRoads;
        roads.append(it.value());
        QVariantList rows;
        for (const auto &road : std::as_const(roads))
            rows.append(QVariantMap{{"id", road.id}, {"location", road.location}, {"name", road.name}});
        const auto key = QStringLiteral("routing/avoidedRoads/") + it.key();
        if (m_settings->contains(key))
            plan.originals.insert(key, m_settings->value(key));
        else
            plan.absent.insert(key);
        plan.updates.insert(key, rows);
    }
    return true;
}

bool RoutePlanner::restoreAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error)
{
    if (QThread::currentThread() != thread()) {
        error = tr("Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (m_changingAvoidedRoads) {
        error = tr("Avoided roads are already being changed.");
        return false;
    }
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    AvoidedRoadsPlan plan;
    if (!planAvoidedRoads(items, unsupported, error, plan))
        return false;
    for (auto it = plan.updates.cbegin(); it != plan.updates.cend(); ++it)
        m_settings->setValue(it.key(), it.value());
    m_settings->sync();
    if (m_settings->status() != QSettings::NoError) {
        for (auto it = plan.originals.cbegin(); it != plan.originals.cend(); ++it)
            m_settings->setValue(it.key(), it.value());
        for (const auto &key : std::as_const(plan.absent))
            m_settings->remove(key);
        m_settings->sync();
        error = tr("Could not save avoided roads; restart and check the settings.");
        return false;
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it)
        m_routingOptions[it.key()].avoidedRoads.append(it.value());
    if (!plan.additions.isEmpty()) {
        emit avoidedRoadsChanged();
        if (m_state == Ready || m_state == Failed || m_state == Calculating)
            calculate();
    }
    return true;
}
