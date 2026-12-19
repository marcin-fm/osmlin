#pragma once

#include <QHash>
#include <QString>
#include <functional>

class QSettings;

// Values use the stable integer representations of RoutePlanner's QML enums.
class NavigationDisplayPreferences
{
public:
    void load(QSettings &settings);
    bool showArrivalTime(const QString &profile) const;
    bool showIntermediateArrivalTime(const QString &profile) const;
    bool snapToRoad(const QString &profile) const;
    int arrivalDistance(const QString &profile, const QString &effective) const;
    bool alwaysShowSpeedLimit(const QString &profile, const QString &effective) const;
    double speedLimitTolerance(const QString &profile, const QString &effective) const;
    int autoZoomScale(const QString &profile) const;
    int autoFollowDelay(const QString &profile, const QString &effective) const;

    bool setShowArrivalTime(const QString &profile, bool value, QSettings *settings);
    bool setShowIntermediateArrivalTime(const QString &profile, bool value, QSettings *settings);
    bool setSnapToRoad(const QString &profile, bool value, QSettings *settings);
    bool setArrivalDistance(const QString &profile, const QString &effective, int value, QSettings *settings);
    bool setAlwaysShowSpeedLimit(const QString &profile, const QString &effective, bool value, QSettings *settings);
    bool setSpeedLimitTolerance(const QString &profile, const QString &effective, double value,
                                double minimum, double maximum, QSettings *settings,
                                const std::function<void()> &beforeMutation);
    bool setAutoZoomScale(const QString &profile, int value, QSettings *settings);
    bool setAutoFollowDelay(const QString &profile, const QString &effective, int value, QSettings *settings);
    bool toggleAutoZoom(const QString &profile, QSettings *settings);

private:
    QHash<QString, bool> m_arrivalTime, m_intermediateArrivalTime, m_snap, m_alwaysSpeed;
    QHash<QString, int> m_arrivalDistance, m_zoom, m_previousZoom, m_followDelay;
    QHash<QString, double> m_speedTolerance;
};
