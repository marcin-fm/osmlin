#pragma once

#include <QGeoPositionInfo>
#include <QVariantMap>
#include <memory>
#include <functional>

namespace OsmAnd { class GpxDocument; }
class Tracks;

namespace NavigationRecovery {

enum class Problem { None, Invalid, TrackUnavailable, WaitingForLocation, TrackCannotOpen, OfflineMapsUnavailable };

struct Assessment {
    Problem problem = Problem::None;
    bool blocked = false;
    std::shared_ptr<const OsmAnd::GpxDocument> document;
};

Assessment assess(const QVariantMap &saved, Tracks *tracks, const QGeoPositionInfo &fix, bool hasMaps);

// Owns the retry gate and the last inputs used by an explicit resume request.
// The planner publishes notifications between transitions where observers can
// synchronously invoke recovery again.
class Session {
public:
    bool pending() const { return m_pending; }
    QString problem() const { return m_problem; }
    Tracks *tracks() const { return m_tracks; }
    const QGeoPositionInfo &fix() const { return m_fix; }

    void load(bool pending);
    void remember(Tracks *tracks, const QGeoPositionInfo &fix);
    bool acceptAssessment(const QString &problem, bool blocked, const std::function<void()> &notify);
    bool requestResume();
    void calculationFailed(const QString &problem);
    void cancel();

private:
    bool m_pending = false;
    bool m_requested = false;
    bool m_blocked = false;
    QString m_problem;
    Tracks *m_tracks = nullptr;
    QGeoPositionInfo m_fix;
};

}
