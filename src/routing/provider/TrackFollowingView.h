#pragma once

#include "TrackFollowingState.h"
#include "routing/announcements/NavigationVoiceView.h"
#include <QtQmlIntegration>

// The observable followed-track state shared with the route planner.
class TrackFollowingView : public NavigationVoiceView
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool followingTrack READ followingTrack NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackFromBeginning READ trackFromBeginning WRITE setTrackFromBeginning NOTIFY trackFromBeginningChanged FINAL)
    Q_PROPERTY(bool trackRouteConnections READ trackRouteConnections WRITE setTrackRouteConnections
               NOTIFY trackRouteConnectionsChanged FINAL)
    Q_PROPERTY(bool trackUsesRoutePoints READ trackUsesRoutePoints NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackConnectRoutePointsStraight READ trackConnectRoutePointsStraight
               WRITE setTrackConnectRoutePointsStraight NOTIFY trackConnectRoutePointsStraightChanged FINAL)
    Q_PROPERTY(bool trackReverse READ trackReverse NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackRecalculateReverse READ trackRecalculateReverse WRITE setTrackRecalculateReverse
               NOTIFY trackReverseStrategyChanged FINAL)
    Q_PROPERTY(bool trackHasSavedRoute READ trackHasSavedRoute NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool canSaveTrack READ canSaveTrack NOTIFY routeChanged FINAL)
public:
    using NavigationVoiceView::NavigationVoiceView;
    bool followingTrack() const { return m_trackFollowing.active(); }
    bool trackFromBeginning() const { return m_trackFollowing.fromBeginning(); }
    const RouteProvider::TrackSelection &trackSelection() const { return m_trackFollowing.selection(); }
    TrackFollowingState &trackFollowingState() { return m_trackFollowing; }
    const TrackFollowingState &trackFollowingState() const { return m_trackFollowing; }
    virtual void setTrackFromBeginning(bool enabled) = 0;
    bool trackRouteConnections() const { return m_trackFollowing.routeConnections(); }
    bool trackUsesRoutePoints() const { return m_trackFollowing.usesRoutePoints(); }
    bool trackConnectRoutePointsStraight() const { return m_trackFollowing.connectRoutePointsStraight(); }
    virtual void setTrackConnectRoutePointsStraight(bool enabled) = 0;
    bool trackReverse() const { return m_trackFollowing.reverse(); }
    bool trackRecalculateReverse() const { return m_trackFollowing.recalculateReverse(); }
    virtual void setTrackRecalculateReverse(bool enabled) = 0;
    bool trackHasSavedRoute() const { return m_trackFollowing.hasSavedRoute(); }
    virtual bool canSaveTrack() const = 0;
    virtual void setTrackRouteConnections(bool enabled) = 0;
signals:
    void trackChanged();
    void trackSelectionChanged();
    void trackConnectRoutePointsStraightChanged();
    void trackFromBeginningChanged();
    void trackRouteConnectionsChanged();
    void trackReverseStrategyChanged();
    void routeChanged();
protected:
    TrackFollowingState m_trackFollowing;
};
