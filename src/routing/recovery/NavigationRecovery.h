#pragma once

#include <QGeoPositionInfo>
#include <QVariantMap>
#include <QPointF>
#include <memory>
#include <optional>

namespace OsmAnd { class GpxDocument; }
class Tracks;
class QSettings;

namespace NavigationRecovery {

inline const QString activeRouteKey = QStringLiteral("navigation/activeRoute");

struct SavedNavigation {
    QString profile;
    bool paused = false;
    bool followingTrack = false;
    QString trackFile;
    int segment = -1;
    int route = -1;
    bool reverse = false;
    bool fromBeginning = false;
    bool routeConnections = false;
    bool connectRoutePointsStraight = false;
    std::optional<double> remaining;
    std::optional<QPointF> trackDestination;
    std::optional<QPointF> destination;
    QList<QPointF> stops;
};

// No value means that an active session cannot be persisted and should be removed.
std::optional<QVariantMap> serialize(const SavedNavigation &state);

enum class Problem { None, Invalid, TrackUnavailable, WaitingForLocation, TrackCannotOpen, OfflineMapsUnavailable };

struct Assessment {
    Problem problem = Problem::None;
    bool blocked = false;
    std::shared_ptr<const OsmAnd::GpxDocument> document;
};

Assessment assess(const QVariantMap &saved, Tracks *tracks, const QGeoPositionInfo &fix, bool hasMaps);

// A quick action can supersede an outstanding arrival calculation. Rollback
// cancels the resume request without consuming the quick-action fix policy.
class GuidanceCalculation {
public:
    void restore(bool paused) { begin(Resume, paused); }
    void afterArrival() { begin(Resume, false); }
    void retarget(bool paused) { begin(QuickAction, paused); }
    void rollbackArrival() { m_purpose = quickAction() ? RolledBackQuickAction : Planning; }
    void pause()
    {
        if (quickAction())
            m_paused = true;
    }
    bool resuming() const { return m_purpose != Planning && m_purpose != RolledBackQuickAction; }
    bool quickAction() const { return m_purpose == QuickAction || m_purpose == RolledBackQuickAction; }
    bool paused() const { return m_paused; }

private:
    enum Purpose { Planning, Resume, QuickAction, RolledBackQuickAction };
    void begin(Purpose purpose, bool paused)
    {
        m_purpose = quickAction() ? QuickAction : purpose;
        m_paused = paused;
    }
    Purpose m_purpose = Planning;
    bool m_paused = false;
};

// Owns the retry gate and the last inputs used by an explicit resume request.
// The planner publishes notifications between transitions where observers can
// synchronously invoke recovery again.
class Session {
public:
    bool pending() const { return m_pending; }
    QString problem() const { return m_problem; }
    Tracks *tracks() const { return m_tracks; }
    const QGeoPositionInfo &fix() const { return m_fix; }

    // Reloading the same store is a new installation. A nested retry or stop
    // supersedes an assessment but must not interrupt preference loading.
    quint64 installation() const { return m_installation; }
    quint64 attempt() const { return m_attempt; }
    void load(bool pending);
    void begin(Tracks *tracks, const QGeoPositionInfo &fix, const QVariant &saved);
    bool report(const QString &problem, bool blocked);
    bool accept();
    bool assessing() const { return m_saved.has_value(); }
    bool matches(const QSettings &settings) const;
    bool interrupt(bool pending);
    void startRestore() { m_restoring = true; }
    bool restoring() const { return m_restoring; }
    void finish() { m_saved.reset(); m_restoring = false; }
    bool requestResume();
    enum class Completion { GuidanceStarted, CalculationFailed };
    // Returns whether failure changed the externally published recovery state.
    bool complete(Completion outcome, bool savedRoutePresent, const QString &problem = {});
    void cancel();

private:
    quint64 m_installation = 0;
    quint64 m_attempt = 0;
    std::optional<QVariant> m_saved;
    bool m_restoring = false;
    bool m_pending = false;
    bool m_requested = false;
    bool m_blocked = false;
    QString m_problem;
    Tracks *m_tracks = nullptr;
    QGeoPositionInfo m_fix;
};

}
