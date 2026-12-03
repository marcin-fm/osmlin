#pragma once

#include <QDateTime>
#include <QGeoCoordinate>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QVariantMap>
#include <QtQmlIntegration>

class SolarWidgets : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QPointF center READ center WRITE setCenter NOTIFY centerChanged FINAL)
    Q_PROPERTY(QVariantMap events READ events NOTIFY eventsChanged FINAL)

public:
    explicit SolarWidgets(QObject *parent = nullptr);

    bool active() const { return m_active; }
    void setActive(bool active);
    QPointF center() const { return m_center; }
    void setCenter(const QPointF &center);
    QVariantMap events() const { return m_events; }

signals:
    void activeChanged();
    void centerChanged();
    void eventsChanged();

private:
    void refresh();

    bool m_active = false;
    QPointF m_center;
    QGeoCoordinate m_lastCenter;
    QDateTime m_sunrise;
    QDateTime m_sunset;
    QDateTime m_calculatedAt;
    QVariantMap m_events;
    QTimer m_settleTimer;
    QTimer m_clockTimer;
};
