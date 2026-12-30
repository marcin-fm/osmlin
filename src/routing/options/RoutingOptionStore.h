#pragma once

#include "routing/RouteProvider.h"

class QSettings;

// Owns persisted router overrides and their parameter catalog. Notifications and
// recalculation remain with the planner, after each completed mutation.
class RoutingOptionStore
{
public:
    void load(QSettings &settings);
    RouteProvider::Options options(const QString &profile) const;
    const QList<RouteProvider::Parameter> &parameters(const QString &profile) const;
    bool setSwitch(const QString &profile, const QString &id, bool enabled, QSettings *settings);
    bool setChoice(const QString &profile, const QString &group, const QString &id, QSettings *settings);
    bool setDimension(const QString &profile, const QString &id, double value, QSettings *settings);
    bool setCalculationMethod(const QString &profile, RouteProvider::CalculationMethod method, QSettings *settings);
    bool setTemporaryLimitations(const QString &profile, bool enabled, QSettings *settings);
    void clearLinkedOverrides(const QString &profile, QSettings *settings);
    void setLinkedSwitch(const QString &profile, const RouteProvider::Parameter &parameter,
                         bool enabled, QSettings *settings);

private:
    friend class MapViewTest;
    friend class StartupSearchScenariosTest;
    void write(const QString &profile, const QString &category, const QString &id,
               const QVariant &value, QSettings *settings);
    mutable QHash<QString, QList<RouteProvider::Parameter>> m_parameters;
    QHash<QString, RouteProvider::Options> m_options;
};
