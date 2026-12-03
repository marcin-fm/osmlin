#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

class DeviceBattery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(int percentage READ percentage NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool charging READ charging NOTIFY readingChanged FINAL)

public:
    using QObject::QObject;

    int percentage() const { return m_reading.percentage; }
    bool charging() const { return m_reading.charging; }
    Q_INVOKABLE void refresh();

    struct Reading {
        int percentage = -1;
        bool charging = false;
    };
    static Reading readProperties(const QVariantMap &properties);

signals:
    void readingChanged();

private:
    QElapsedTimer m_checked;
    Reading m_reading;
};
