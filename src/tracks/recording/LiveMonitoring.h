#pragma once

#include <QGeoPositionInfo>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QQueue>
#include <QtQml/qqmlregistration.h>
#include <functional>

class ApplicationProfiles;
class QSettings;
class TrackRecorder;

class LiveMonitoring final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QString urlTemplate READ urlTemplate NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int interval READ interval NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int maximumAge READ maximumAge NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    struct Navigation {
        qint64 arrivalDuration = 0;
        qint64 nextStopDuration = 0;
        int remainingDistance = 0;
        int nextStopDistance = 0;
        int batteryLevel = -1;
        bool hasRoute = false;

        void setRoute(double remainingSeconds, double secondsToStop, double remaining, double remainingToStop);
    };

    LiveMonitoring(QSettings &settings, const ApplicationProfiles &profiles,
                   std::function<qint64()> wallClock = {},
                   std::function<qint64()> elapsedClock = {});

    bool enabled() const { return m_enabled; }
    QString urlTemplate() const { return m_template; }
    int interval() const { return m_interval; }
    int maximumAge() const { return m_maximumAge; }
    QString error() const { return m_error; }

    Q_INVOKABLE bool setOptions(bool enabled, const QString &urlTemplate, int interval, int maximumAge);
    void setRecording(bool recording);
    bool acceptsFix(const QGeoPositionInfo &fix, const TrackRecorder &recorder);
    void reportFix(const QGeoPositionInfo &fix, int minimumDistance, const Navigation &navigation);
    static int distanceToMarker(const QGeoCoordinate &location, const QGeoCoordinate &marker);

signals:
    void optionsChanged();
    void errorChanged();

private:
    struct Sample {
        QUrl url;
        qint64 queuedAt;
    };

    static QUrl expand(const QString &urlTemplate, const QGeoPositionInfo &fix,
                       const Navigation &navigation, qint64 time);
    QString settingsKey() const;
    void restoreOptions();
    void clearPending();
    void sendNext();
    void setError(const QString &error);

    QSettings &m_settings;
    const ApplicationProfiles &m_profiles;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    std::function<qint64()> m_wallClock;
    std::function<qint64()> m_elapsedClock;
    QQueue<Sample> m_pending;
    QGeoCoordinate m_lastPoint;
    qint64 m_lastSampleElapsed = 0;
    bool m_enabled = false;
    bool m_recording = false;
    QString m_template;
    int m_interval = 5;
    int m_maximumAge = 900;
    QString m_error;
};
