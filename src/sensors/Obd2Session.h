#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <optional>
#include <array>

class QIODevice;

// The transport is an open, bidirectional ELM327 stream; the session does not own it.
class Obd2Session : public QObject
{
    Q_OBJECT

public:
    enum class Reading { Speed, EngineRpm, CoolantTemperature, IntakeTemperature,
                         AmbientTemperature, OilTemperature, FuelPressure, FuelLevel,
                         EngineLoad, Throttle, BatteryVoltage, EngineRuntime, FuelRate,
                         AdapterBatteryVoltage, Count };

    explicit Obd2Session(QObject *parent = nullptr);
    void start(QIODevice &transport);
    void stop();
    int speedKmh() const { return m_speed; }
    int engineRpm() const { return m_rpm; }
    std::optional<double> reading(Reading reading) const;

    static std::optional<int> decodeReading(Reading reading, QByteArray response);
    static std::optional<double> decodeMetric(Reading reading, QByteArray response);

signals:
    void initialized();
    void readingsChanged();
    void failed(const QString &message);

private:
    friend class MapViewTest;
    friend class Obd2ReadingTest;
    void sendCommand();
    void readResponse();
    void fail(const QString &message);
    void setReading(Reading reading, int value);

    QPointer<QIODevice> m_transport;
    QTimer m_poll;
    QTimer m_timeout;
    QTimer m_speedExpiry;
    QTimer m_rpmExpiry;
    QTimer m_metricExpiry;
    QByteArray m_response;
    int m_initIndex = 0;
    Reading m_reading = Reading::Speed;
    int m_pollPhase = 0;
    int m_nextMetric = static_cast<int>(Reading::CoolantTemperature);
    int m_speed = -1;
    int m_rpm = -1;
    std::array<std::optional<double>, static_cast<int>(Reading::Count)> m_metrics{};
    std::array<qint64, static_cast<int>(Reading::Count)> m_metricTimes{};
};
