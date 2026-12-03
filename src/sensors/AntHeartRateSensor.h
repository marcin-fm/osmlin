#pragma once

#include <QByteArray>
#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QtQmlIntegration>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class AntHeartRateSensor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(int beatsPerMinute READ beatsPerMinute NOTIFY readingChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)

public:
    using Sample = std::function<void(int)>;
    using Session = std::function<QString(const std::atomic_bool &, int, const Sample &)>;

    explicit AntHeartRateSensor(QObject *parent = nullptr);
    explicit AntHeartRateSensor(Session session, QObject *parent = nullptr);
    ~AntHeartRateSensor() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool supported() const;
    bool connected() const { return m_connected; }
    bool running() const { return m_running; }
    int beatsPerMinute() const { return m_beatsPerMinute; }
    QString error() const { return m_error; }
    std::optional<int> recordingHeartRate() const;

    Q_INVOKABLE void start(int deviceNumber = 0);
    Q_INVOKABLE void stop();

    struct Frame {
        quint8 id;
        QByteArray payload;
    };
    static QList<Frame> readFrames(QByteArray &buffer, QByteArrayView data);
    static std::optional<int> decodeMeasurement(const Frame &frame);

signals:
    void enabledChanged();
    void stateChanged();
    void readingChanged();

private:
    void setReading(int beatsPerMinute);

    Session m_runSession;
    QFutureWatcher<QString> m_session;
    QTimer m_expiry;
    std::shared_ptr<std::atomic_bool> m_stop;
    bool m_enabled = false;
    bool m_running = false;
    bool m_connected = false;
    int m_beatsPerMinute = 0;
    QString m_error;
};
