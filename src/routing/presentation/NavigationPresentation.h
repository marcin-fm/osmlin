#pragma once

#include "routing/RouteProgress.h"
#include "settings/UnitFormatter.h"

#include <QGeoPositionInfo>
#include <QVariantMap>
#include <functional>

namespace NavigationPresentation
{
class State
{
public:
    struct ResetChanges { bool guidance; bool edge; bool navigation; };

    qsizetype edge() const { return m_edge; }
    const QString &guidance() const { return m_guidance; }
    const QVariantMap &navigation() const { return m_navigation; }
    bool setEdge(qsizetype edge);
    bool advanceEdge(qsizetype edge);
    bool setGuidance(QString guidance, bool arrived = false);
    bool setNavigation(QVariantMap navigation);
    ResetChanges reset(bool guidanceActive);

private:
    qsizetype m_edge = -1;
    QString m_guidance;
    QVariantMap m_navigation;
};

struct Preferences {
    std::function<UnitFormatter::SpeedUnit()> speedUnit;
    std::function<UnitFormatter::DistanceUnit()> distanceUnit;
    std::function<double()> speedLimitTolerance;
    std::function<bool()> alwaysShowSpeedLimit;
    std::function<bool()> fastProfile;
};

QVariantMap build(const RouteProvider::Route &route, const RouteProgress::Update &progress,
                  const QGeoPositionInfo &fix, bool guiding, bool rerouting,
                  bool trackUsesLinkedRoad, const Preferences &preferences);
QString guidanceText(const RouteProgress::Update &progress, bool rerouting, bool aircraftProfile,
                     UnitFormatter::DistanceUnit distanceUnit);
}
