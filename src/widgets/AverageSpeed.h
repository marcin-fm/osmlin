#pragma once

#include <QGeoPositionInfo>
#include <QObject>
#include <QtQmlIntegration>
#include <deque>
#include <limits>

// Shared, real-device speed samples. Consumers choose their own window and reset time.
class AverageSpeed : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(double value READ value NOTIFY changed FINAL)
public:
    using QObject::QObject;
    void addFix(const QGeoPositionInfo &fix, qint64 now);
    double average(qint64 now, qint64 interval, bool skipStops, double threshold,
                   qint64 start = 0) const;
    double value() const;
    Q_INVOKABLE void configure(int intervalSeconds, bool skipStops, int speedUnit);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void refresh();
signals:
    void changed();
private:
    struct Sample { qint64 time; double speed; };
    std::deque<Sample> m_samples;
    qint64 m_start = 0;
    int m_interval = 1800;
    int m_unit = 0;
    bool m_skipStops = true;
};
