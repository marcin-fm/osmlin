#pragma once

#include <QObject>
#include <QVariant>
#include <QtQmlIntegration>

// Observable per-profile voice guidance preferences.
class NavigationVoiceView : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool voiceMuted READ voiceMuted WRITE setVoiceMuted NOTIFY voiceMutedChanged FINAL)
    Q_PROPERTY(QString voiceProvider READ voiceProvider WRITE setVoiceProvider NOTIFY voiceProviderChanged FINAL)
    Q_PROPERTY(QVariantList voiceProviders READ voiceProviders NOTIFY voiceProvidersChanged FINAL)
    Q_PROPERTY(bool speakStreetNames READ speakStreetNames WRITE setSpeakStreetNames NOTIFY speakStreetNamesChanged FINAL)
    Q_PROPERTY(bool speakExitNumbers READ speakExitNumbers WRITE setSpeakExitNumbers NOTIFY speakExitNumbersChanged FINAL)
    Q_PROPERTY(bool turnByTurnDirections READ turnByTurnDirections WRITE setTurnByTurnDirections NOTIFY turnByTurnDirectionsChanged FINAL)
    Q_PROPERTY(int keepInforming READ keepInforming WRITE setKeepInforming NOTIFY keepInformingChanged FINAL)
    Q_PROPERTY(bool speakGpsStatus READ speakGpsStatus WRITE setSpeakGpsStatus NOTIFY speakGpsStatusChanged FINAL)
    Q_PROPERTY(int spokenWarnings READ spokenWarnings NOTIFY spokenWarningsChanged FINAL)
    Q_PROPERTY(double speedLimitTolerance READ speedLimitTolerance WRITE setSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
    Q_PROPERTY(double minimumSpeedLimitTolerance READ minimumSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
    Q_PROPERTY(double maximumSpeedLimitTolerance READ maximumSpeedLimitTolerance NOTIFY speedLimitToleranceChanged FINAL)
public:
    using QObject::QObject;
    virtual bool voiceMuted() const = 0;
    virtual void setVoiceMuted(bool muted) = 0;
    virtual QString voiceProvider() const = 0;
    virtual void setVoiceProvider(const QString &provider) = 0;
    virtual QVariantList voiceProviders() const = 0;
    virtual void setAvailableVoiceEngines(const QStringList &engines) = 0;
    virtual bool speakStreetNames() const = 0;
    virtual void setSpeakStreetNames(bool enabled) = 0;
    virtual bool speakExitNumbers() const = 0;
    virtual void setSpeakExitNumbers(bool enabled) = 0;
    virtual bool turnByTurnDirections() const = 0;
    virtual void setTurnByTurnDirections(bool enabled) = 0;
    virtual int keepInforming() const = 0;
    virtual void setKeepInforming(int minutes) = 0;
    virtual bool speakGpsStatus() const = 0;
    virtual void setSpeakGpsStatus(bool enabled) = 0;
    virtual int spokenWarnings() const = 0;
    virtual double speedLimitTolerance() const = 0;
    virtual double minimumSpeedLimitTolerance() const = 0;
    virtual double maximumSpeedLimitTolerance() const = 0;
    virtual void setSpeedLimitTolerance(double value) = 0;
signals:
    void voiceMutedChanged();
    void voiceProviderChanged();
    void voiceProvidersChanged();
    void speakStreetNamesChanged();
    void speakExitNumbersChanged();
    void turnByTurnDirectionsChanged();
    void keepInformingChanged();
    void speakGpsStatusChanged();
    void spokenWarningsChanged();
    void speedLimitToleranceChanged();
};
