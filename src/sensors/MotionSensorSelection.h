#pragma once

#include <QObject>
#include <QtQmlIntegration>

class MotionSensorSelection final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    enum Source { None, Cycling, Running };
    Q_ENUM(Source)

    Q_INVOKABLE static Source select(const QString &profile, bool cyclingConnected, bool runningConnected)
    {
        if (runningConnected && (!cyclingConnected || profile == QStringLiteral("pedestrian")))
            return Running;
        return cyclingConnected ? Cycling : None;
    }
};
