#include "AvoidedRoads.h"
#include "routing/RoutePlanner.h"

#include <QCoreApplication>
#include <QPointer>
#include <QScopeGuard>
#include <QGeoCoordinate>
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

AvoidedRoads::AvoidedRoads(QObject *owner, Context context)
    : m_owner(owner), m_context(std::move(context))
{
    QObject::connect(&m_roadLookup, &QFutureWatcherBase::finished, m_owner, [this] {
        if (m_stopped)
            return;
        const QPointer<QObject> alive(m_owner);
        m_completingRoadLookup = true;
        const auto completing = qScopeGuard([this, alive] {
            if (alive)
                m_completingRoadLookup = false;
        });
        m_roadLookupPending = false;
        const auto notify = m_context.availabilityChanged;
        notify();
        if (!alive || m_stopped || m_discardRoadLookup || !m_context.eligible())
            return;
        if (const auto road = m_roadLookup.result())
            add(*road);
        else
            m_context.failed(QCoreApplication::translate("RoutePlanner", "No routable road was found near this point."));
    });
}

AvoidedRoads::~AvoidedRoads()
{
    QObject::disconnect(&m_roadLookup, nullptr, m_owner, nullptr);
    discardLookup();
    waitForFinished();
}

void AvoidedRoads::waitForFinished()
{
    m_roadLookup.waitForFinished();
}

void AvoidedRoads::load(QSettings &settings)
{
    m_roads.clear();
    settings.beginGroup(QStringLiteral("routing/avoidedRoads"));
    for (const auto &profile : settings.childKeys()) {
        for (const auto &value : settings.value(profile).toList()) {
            const auto row = value.toMap();
            bool idValid = false;
            const auto id = row.value(QStringLiteral("id")).toLongLong(&idValid);
            const auto location = row.value(QStringLiteral("location"));
            const auto point = location.toPointF();
            if (idValid && location.canConvert<QPointF>() && QGeoCoordinate(point.y(), point.x()).isValid())
                m_roads[profile].append({id, point, row.value(QStringLiteral("name")).toString()});
        }
    }
    settings.endGroup();
}

QVariantList AvoidedRoads::rows(const QString &profile) const
{
    QVariantList rows;
    for (const auto &road : m_roads.value(profile)) {
        rows.append(QVariantMap{
            {QStringLiteral("name"), road.name.isEmpty() ? QCoreApplication::translate("RoutePlanner", "Unnamed road") : road.name},
            {QStringLiteral("location"), road.location}
        });
    }
    return rows;
}

void AvoidedRoads::avoid(const QPointF &point, double routeSearchRadius)
{
    if (m_stopped || m_changingAvoidedRoads || m_completingRoadLookup || !m_context.eligible()
        || !QGeoCoordinate(point.y(), point.x()).isValid())
        return;
    if (const auto road = RouteProvider::roadOnRoute(m_context.route(), point, routeSearchRadius)) {
        add(*road);
        return;
    }
    m_discardRoadLookup = false;
    m_progress = std::make_shared<RouteProvider::ApproximationProgress>();
    m_roadLookupPending = true;
    const QPointer<QObject> alive(m_owner);
    const auto notify = m_context.availabilityChanged;
    notify();
    if (!alive || m_stopped)
        return;
    m_roadLookup.setFuture(QtConcurrent::run(RouteProvider::nearbyRoad, m_context.maps(), point,
                                             m_context.profile(), m_progress));
}

void AvoidedRoads::add(const RouteProvider::Road &road)
{
    if (m_changingAvoidedRoads)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto &roads = m_roads[m_context.profile()];
    if (std::any_of(roads.cbegin(), roads.cend(), [&road](const auto &item) { return item.id == road.id; })) {
        m_context.failed(QCoreApplication::translate("RoutePlanner", "This road is already avoided for this profile."));
        return;
    }
    roads.append(road);
    save();
}

void AvoidedRoads::remove(int index)
{
    if (m_changingAvoidedRoads || m_completingRoadLookup)
        return;
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    auto options = m_roads.find(m_context.profile());
    if (m_context.navigating() || options == m_roads.end() || index < 0 || index >= options->size())
        return;
    options->removeAt(index);
    save();
}

void AvoidedRoads::save()
{
    if (auto *settings = m_context.settings()) {
        QVariantList rows;
        for (const auto &road : std::as_const(m_roads[m_context.profile()])) {
            rows.append(QVariantMap{
                {QStringLiteral("id"), road.id},
                {QStringLiteral("location"), road.location},
                {QStringLiteral("name"), road.name}
            });
        }
        settings->setValue(QStringLiteral("routing/avoidedRoads/") + m_context.profile(), rows);
    }
    m_context.changed();
}

QJsonArray AvoidedRoads::backup() const
{
    QJsonArray result;
    for (auto it = m_roads.cbegin(); it != m_roads.cend(); ++it) {
        for (const auto &road : it.value())
            result.append(QJsonObject{{"latitude", road.location.y()}, {"longitude", road.location.x()},
                                      {"name", road.name}, {"appModeKey", it.key()}, {"roadId", road.id}});
    }
    return result;
}

bool AvoidedRoads::plan(const QJsonArray &items, QStringList &unsupported, QString &error,
                        Plan &plan) const
{
    if (QThread::currentThread() != m_owner->thread()) {
        error = QCoreApplication::translate("RoutePlanner", "Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (!m_context.settings() || m_context.navigating() || m_roadLookupPending || m_completingRoadLookup) {
        error = QCoreApplication::translate("RoutePlanner", "Avoided roads cannot be restored while navigation or a road lookup is active, or settings are unavailable.");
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
            error = QCoreApplication::translate("RoutePlanner", "The backup contains an invalid avoided road.");
            return false;
        }
        const auto profile = mode.toString();
        if (!RouteProvider::usesOfflineRouter(profile) || profile.contains(u'/')) {
            unsupported.append(QCoreApplication::translate("RoutePlanner", "avoided roads profile: %1").arg(profile));
            continue;
        }
        if (!direction.isUndefined()) {
            unsupported.append(QCoreApplication::translate("RoutePlanner", "directional avoided roads"));
            continue;
        }
        static const QSet<QString> supportedFields{QStringLiteral("latitude"), QStringLiteral("longitude"),
            QStringLiteral("roadId"), QStringLiteral("name"), QStringLiteral("appModeKey"), QStringLiteral("direction")};
        for (auto field = row.constBegin(); field != row.constEnd(); ++field) {
            if (!supportedFields.contains(field.key()))
                unsupported.append(QCoreApplication::translate("RoutePlanner", "avoided roads field: %1").arg(field.key()));
        }
        const auto key = profile + u':' + QString::number(id);
        const auto existing = m_roads.value(profile);
        if (seen.contains(key) || std::any_of(existing.cbegin(), existing.cend(), [id](const auto &road) { return road.id == id; })) {
            error = QCoreApplication::translate("RoutePlanner", "The backup contains an avoided road that conflicts with an existing road.");
            return false;
        }
        seen.insert(key);
        plan.additions[profile].append({id, QPointF(lon.toDouble(), lat.toDouble()), name.toString()});
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it) {
        auto roads = m_roads.value(it.key());
        roads.append(it.value());
        QVariantList rows;
        for (const auto &road : std::as_const(roads))
            rows.append(QVariantMap{{"id", road.id}, {"location", road.location}, {"name", road.name}});
        const auto key = QStringLiteral("routing/avoidedRoads/") + it.key();
        if (m_context.settings()->contains(key))
            plan.originals.insert(key, m_context.settings()->value(key));
        else
            plan.absent.insert(key);
        plan.updates.insert(key, rows);
    }
    return true;
}

bool AvoidedRoads::restore(const QJsonArray &items, QStringList &unsupported, QString &error)
{
    if (QThread::currentThread() != m_owner->thread()) {
        error = QCoreApplication::translate("RoutePlanner", "Avoided roads must be restored on their owning thread.");
        return false;
    }
    if (m_changingAvoidedRoads) {
        error = QCoreApplication::translate("RoutePlanner", "Avoided roads are already being changed.");
        return false;
    }
    QScopedValueRollback changing(m_changingAvoidedRoads, true);
    Plan plan;
    if (!this->plan(items, unsupported, error, plan))
        return false;
    auto *settings = m_context.settings();
    for (auto it = plan.updates.cbegin(); it != plan.updates.cend(); ++it)
        settings->setValue(it.key(), it.value());
    settings->sync();
    if (settings->status() != QSettings::NoError) {
        for (auto it = plan.originals.cbegin(); it != plan.originals.cend(); ++it)
            settings->setValue(it.key(), it.value());
        for (const auto &key : std::as_const(plan.absent))
            settings->remove(key);
        settings->sync();
        error = QCoreApplication::translate("RoutePlanner", "Could not save avoided roads; restart and check the settings.");
        return false;
    }
    for (auto it = plan.additions.cbegin(); it != plan.additions.cend(); ++it)
        m_roads[it.key()].append(it.value());
    if (!plan.additions.isEmpty())
        m_context.changed();
    return true;
}

AvoidedRoads::Context RoutePlanner::avoidedRoadsContext()
{
    return {
        [this] { return m_profileTransaction.router(); },
        [this] { return m_maps; },
        [this]() -> const RouteProvider::Route & { return m_result.m_route; },
        [this] { return canAvoidRoad(); },
        [this] { return m_calculationLifecycle.live().active(); },
        [this] { return m_settings; },
        [this] { emit canAvoidRoadChanged(); },
        [this] {
            emit avoidedRoadsChanged();
            if (m_state == Ready || m_state == Failed || m_state == Calculating)
                calculate();
        },
        [this](const QString &message) { emit roadAvoidanceFailed(message); }
    };
}

QVariantList RoutePlanner::avoidedRoads() const { return m_avoidedRoads.rows(m_profileTransaction.router()); }
bool RoutePlanner::canAvoidRoad() const
{
    return !m_maps.isEmpty() && !m_calculationLifecycle.live().active() && !m_avoidedRoads.pending() && usesOfflineRouter();
}
void RoutePlanner::avoidRoad(const QPointF &point, double radius) { m_avoidedRoads.avoid(point, radius); }
void RoutePlanner::removeAvoidedRoad(int index) { m_avoidedRoads.remove(index); }
QJsonArray RoutePlanner::avoidedRoadsForBackup() const { return m_avoidedRoads.backup(); }
bool RoutePlanner::restoreAvoidedRoads(const QJsonArray &items, QStringList &unsupported, QString &error)
{
    return m_avoidedRoads.restore(items, unsupported, error);
}
