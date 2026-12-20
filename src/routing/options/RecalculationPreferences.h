#pragma once

#include <QHash>
#include <QString>

class QSettings;

// Owns per-routing-profile recalculation defaults, validation and persistence.
class RecalculationPreferences
{
public:
    void load(QSettings &settings);
    bool offRoute(const QString &profile) const;
    bool setOffRoute(const QString &profile, bool enabled, QSettings *settings);
    bool wrongDirection(const QString &profile) const;
    bool setWrongDirection(const QString &profile, bool enabled, QSettings *settings);
    double distance(const QString &profile) const;
    bool setDistance(const QString &profile, double value, QSettings *settings);

private:
    QHash<QString, bool> m_offRoute;
    QHash<QString, bool> m_wrongDirection;
    QHash<QString, double> m_distance;
};
