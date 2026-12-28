#pragma once

#include "routing/RouteProvider.h"
#include "settings/UnitFormatter.h"

#include <QFutureWatcher>
#include <QGeoPositionInfo>
#include <QObject>

#include <functional>

class LinkedRoadSpeed : public QObject
{
    Q_OBJECT

public:
    struct Inputs {
        QList<QUrl> maps;
        QGeoPositionInfo fix;
        bool following = false;
        bool guiding = false;
        bool publicTransport = false;
        bool alwaysShow = false;
        bool useLinkedRoad = false;
        double routeSpeed = 0;
        QString profile;
        UnitFormatter::SpeedUnit speedUnit = UnitFormatter::KilometersPerHour;
        bool fastProfile = false;
    };
    using Supplier = std::function<Inputs()>;
    using Lookup = std::function<RouteProvider::RoadSpeed(const QList<QUrl> &, const QPointF &, const QString &,
                                                          const RouteProvider::WorkerProgress &)>;

    explicit LinkedRoadSpeed(Supplier supplier, Lookup lookup = RouteProvider::nearbyRoadSpeed);
    ~LinkedRoadSpeed() override;

    QString linkedLabel() const { return m_linkedLabel; }
    QString widgetLabel() const { return m_widgetLabel; }
    bool widgetEnabled() const { return m_widgetEnabled; }
    void setWidgetEnabled(bool enabled);
    void reset();
    void refresh();
    void stop();
    void waitForFinished();

signals:
    void linkedLabelChanged();
    void widgetLabelChanged();
    void widgetEnabledChanged();

private:
    Supplier m_supplier;
    Lookup m_lookup;
    RouteProvider::WorkerProgress m_progress;
    bool m_stopped = false;
    QFutureWatcher<RouteProvider::RoadSpeed> m_worker;
    RouteProvider::RoadSpeed m_road;
    QGeoCoordinate m_query;
    QString m_linkedLabel;
    QString m_widgetLabel;
    bool m_widgetEnabled = false;
    bool m_discard = false;
};
