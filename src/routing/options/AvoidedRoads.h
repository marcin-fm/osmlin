#pragma once

#include "routing/RouteProvider.h"

#include <QFutureWatcher>
#include <QJsonArray>
#include <QMap>
#include <QObject>
#include <QSet>

#include <functional>

class QSettings;

class AvoidedRoads
{
public:
    struct Context {
        std::function<QString()> profile;
        std::function<QList<QUrl>()> maps;
        std::function<const RouteProvider::Route &()> route;
        std::function<bool()> eligible;
        std::function<bool()> navigating;
        std::function<QSettings *()> settings;
        std::function<void()> availabilityChanged;
        std::function<void()> changed;
        std::function<void(const QString &)> failed;
    };

    explicit AvoidedRoads(QObject *owner, Context context);
    ~AvoidedRoads();
    void waitForFinished();
    void stop()
    {
        m_stopped = true;
        m_roadLookupPending = false;
        discardLookup();
    }
    void discardLookup()
    {
        m_discardRoadLookup = true;
        if (m_progress)
            m_progress->cancelled = true;
    }
    bool pending() const { return m_roadLookupPending; }
    void load(QSettings &settings);
    QList<RouteProvider::Road> roads(const QString &profile) const { return m_roads.value(profile); }
    QVariantList rows(const QString &profile) const;
    void avoid(const QPointF &point, double radius);
    void remove(int index);
    QJsonArray backup() const;
    bool restore(const QJsonArray &items, QStringList &unsupported, QString &error);

private:
    friend class MapViewTest;
    friend class AvoidedRoadRestoreTest;
    friend class TrackTargetTest;
    struct Plan {
        QMap<QString, QList<RouteProvider::Road>> additions;
        QMap<QString, QVariant> originals;
        QMap<QString, QVariantList> updates;
        QSet<QString> absent;
    };
    bool plan(const QJsonArray &items, QStringList &unsupported, QString &error, Plan &plan) const;
    void add(const RouteProvider::Road &road);
    void save();

    QObject *m_owner;
    Context m_context;
    QHash<QString, QList<RouteProvider::Road>> m_roads;
    QFutureWatcher<std::optional<RouteProvider::Road>> m_roadLookup;
    RouteProvider::WorkerProgress m_progress;
    bool m_stopped = false;
    bool m_roadLookupPending = false;
    bool m_completingRoadLookup = false;
    bool m_discardRoadLookup = false;
    bool m_changingAvoidedRoads = false;
};
