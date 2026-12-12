#pragma once

#include "Tracks.h"
#include "ElevationAnalysis.h"

#include <QGeoPositionInfo>
#include <QLockFile>
#include <QObject>
#include <QSqlDatabase>
#include <QtQmlIntegration>

#include <functional>
#include <optional>

class MapLocation;
class ApplicationProfiles;
class QSettings;

// The persistent recording buffer from Android's SavingTrackHelper.
class TrackRecorder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(int pointCount READ pointCount NOTIFY pointsChanged FINAL)
    Q_PROPERTY(QVariantList waypoints READ waypoints NOTIFY waypointsChanged FINAL)
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY visibilityChanged FINAL)
    Q_PROPERTY(bool canSave READ canSave NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double distance READ distance NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double duration READ duration NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double maximumSpeed READ maximumSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double tripAverageSpeed READ tripAverageSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double movingTime READ movingTime NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double ascent READ ascent NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double descent READ descent NOTIFY pointsChanged FINAL)
    Q_PROPERTY(int lastUphillSlope READ lastUphillSlope NOTIFY pointsChanged FINAL)
    Q_PROPERTY(int lastDownhillSlope READ lastDownhillSlope NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastUphillMovingTime READ lastUphillMovingTime NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastDownhillMovingTime READ lastDownhillMovingTime NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastUphillAverageSpeed READ lastUphillAverageSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastDownhillAverageSpeed READ lastDownhillAverageSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastUphillMaximumSpeed READ lastUphillMaximumSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(double lastDownhillMaximumSpeed READ lastDownhillMaximumSpeed NOTIFY pointsChanged FINAL)
    Q_PROPERTY(bool segmentPending READ segmentPending NOTIFY pointsChanged FINAL)
    Q_PROPERTY(int interval READ interval NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int minimumDistance READ minimumDistance NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int maximumAccuracy READ maximumAccuracy NOTIFY optionsChanged FINAL)
    Q_PROPERTY(int minimumSpeed READ minimumSpeed NOTIFY optionsChanged FINAL)
    Q_PROPERTY(bool autoSplit READ autoSplit NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QString activity READ activity NOTIFY optionsChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    enum State { Idle, Recording, Paused };
    Q_ENUM(State)

    struct CyclingSample {
        std::optional<double> speed;
        std::optional<double> cadence;
        std::optional<double> distance;
    };

    TrackRecorder(Tracks &tracks, MapLocation &location, const QString &databasePath,
                  QSettings *settings = nullptr, const ApplicationProfiles *profiles = nullptr,
                  std::function<std::optional<int>()> heartRate = {},
                  std::function<CyclingSample()> cycling = {});
    ~TrackRecorder() override;

    State state() const;
    int pointCount() const;
    bool canSave() const;
    bool shown() const { return m_shown; }
    void setShown(bool shown);
    double distance() const { return m_distance; }
    double duration() const { return m_durationMs / 1000.0; }
    double maximumSpeed() const { return m_maximumSpeed; }
    double tripAverageSpeed() const;
    double movingTime() const { return m_movingTimeMs / 1000.0; }
    double ascent() const { return m_ascent; }
    double descent() const { return m_descent; }
    int lastUphillSlope() const { return m_lastUphillSlope.percent(); }
    int lastDownhillSlope() const { return m_lastDownhillSlope.percent(); }
    double lastUphillMovingTime() const { return m_lastUphillSlope.movingTimeMs / 1000.0; }
    double lastDownhillMovingTime() const { return m_lastDownhillSlope.movingTimeMs / 1000.0; }
    double lastUphillAverageSpeed() const { return m_lastUphillSlope.averageSpeed(); }
    double lastDownhillAverageSpeed() const { return m_lastDownhillSlope.averageSpeed(); }
    double lastUphillMaximumSpeed() const { return m_lastUphillSlope.maxSpeed; }
    double lastDownhillMaximumSpeed() const { return m_lastDownhillSlope.maxSpeed; }
    bool segmentPending() const { return m_segmentPending; }
    int interval() const { return m_interval; }
    int minimumDistance() const { return m_minimumDistance; }
    int maximumAccuracy() const { return m_maximumAccuracy; }
    int minimumSpeed() const { return m_minimumSpeed; }
    bool autoSplit() const { return m_autoSplit; }
    QString activity() const { return m_activity; }
    QString error() const;
    QList<Tracks::Segment> visibleSegments() const;
    QList<QGeoPositionInfo> recordedPositions() const;
    QVariantList waypoints() const;
    bool passesQualityFilters(const QGeoPositionInfo &fix) const;
    static QDateTime recordingTimestamp(const QDateTime &fixTime, const QDateTime &now);

    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE bool startNewSegment();
    Q_INVOKABLE bool finish();
    Q_INVOKABLE bool saveAndContinue();
    Q_INVOKABLE void discard();
    Q_INVOKABLE bool setOptions(int interval, int minimumDistance, int maximumAccuracy, int minimumSpeed);
    Q_INVOKABLE bool setAutoSplit(bool enabled);
    Q_INVOKABLE bool setActivity(const QString &activity);
    Q_INVOKABLE QVariantList activityOptions() const;
    Q_INVOKABLE bool addWaypoint(const QPointF &location, const QString &name,
                                 const QString &category, const QString &description,
                                 const QVariantMap &appearance = {});
    Q_INVOKABLE bool updateWaypoint(qint64 id, const QString &name, const QString &category,
                                    const QString &description, const QVariantMap &appearance = {});
    Q_INVOKABLE bool removeWaypoint(qint64 id);

signals:
    void stateChanged();
    void pointsChanged();
    void waypointsChanged();
    void visibilityChanged();
    void optionsChanged();
    void errorChanged();

private:
    struct RecordedFix {
        QGeoPositionInfo position;
        std::optional<int> heartRate;
        CyclingSample cycling;
    };

    struct RecordedWaypoint {
        qint64 id;
        QPointF location;
        QDateTime time;
        QString name;
        QString category;
        QString description;
        QString color;
        QString icon;
        QString background;
        QString address;
    };
    struct ElevationSample {
        QPointF location;
        double elevation;
    };

    void startDraft(const QDateTime &time);
    void recordFix(const QGeoPositionInfo &fix);
    void appendFix(const QGeoPositionInfo &fix, std::optional<int> heartRate,
                   const CyclingSample &cycling, bool newSegment);
    void saveOptions(bool saveActivity = false);
    void restoreOptions();
    void restoreDraft();
    void resetDraftData();
    bool saveDraft();
    bool clearDraft(State nextState);
    void setState(State state);
    void setError(const QString &error);

    Tracks &m_tracks;
    MapLocation &m_location;
    QSettings *m_settings;
    const ApplicationProfiles *m_profiles;
    std::function<std::optional<int>()> m_heartRate;
    std::function<CyclingSample()> m_cycling;
    QLockFile m_lock;
    QSqlDatabase m_database;
    QList<QList<RecordedFix>> m_segments;
    QList<RecordedWaypoint> m_waypoints;
    QString m_trackName;
    QString m_fileStem;
    QString m_error;
    QString m_activity;
    int m_pointCount = 0;
    bool m_shown = true;
    bool m_autoSplit = true;
    double m_distance = 0;
    double m_maximumSpeed = 0;
    double m_ascent = 0;
    double m_descent = 0;
    double m_completedAscent = 0;
    double m_completedDescent = 0;
    QList<ElevationSample> m_elevationSection;
    ElevationAnalysis::Slope m_lastUphillSlope;
    ElevationAnalysis::Slope m_lastDownhillSlope;
    qint64 m_durationMs = 0;
    qint64 m_movingTimeMs = 0;
    bool m_hasRecordedSpeed = false;
    int m_interval = 5;
    int m_minimumDistance = 0;
    int m_maximumAccuracy = 50;
    int m_minimumSpeed = 0;
    bool m_segmentPending = false;
    State m_state = Idle;
};
