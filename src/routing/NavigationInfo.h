#pragma once

#include <QAccessible>
#include <QAudioOutput>
#include <QCompass>
#include <QElapsedTimer>
#include <QGeoCoordinate>
#include <QMediaPlayer>
#include <QPointer>
#include <QStringList>
#include <QtQmlIntegration>

#include <optional>

class ApplicationProfiles;
class MapLocation;
class QGeoPositionInfo;
class QSettings;
class RoutePlanner;

class NavigationInfo final : public QObject, private QAccessible::ActivationObserver
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Navigation information is owned by the application")
    Q_PROPERTY(bool pluginEnabled READ pluginEnabled WRITE setPluginEnabled FINAL)
    Q_PROPERTY(Mode mode READ mode WRITE setMode NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged FINAL)
    Q_PROPERTY(bool clockDirections READ clockDirections WRITE setClockDirections NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool smartAnnouncements READ smartAnnouncements WRITE setSmartAnnouncements NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool directionHaptics READ directionHaptics WRITE setDirectionHaptics NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool directionAudio READ directionAudio WRITE setDirectionAudio NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int announcementSeconds READ announcementSeconds WRITE setAnnouncementSeconds NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY automaticChanged FINAL)
    Q_PROPERTY(bool hasTarget READ hasTarget NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool headingAvailable READ headingAvailable NOTIFY statusChanged FINAL)
    Q_PROPERTY(QStringList status READ status NOTIFY statusChanged FINAL)

public:
    enum Mode { System, On, Off };
    Q_ENUM(Mode)
    NavigationInfo(MapLocation &location, ApplicationProfiles &profiles, QSettings &settings);
    ~NavigationInfo() override;

    void setRoutePlanner(RoutePlanner *planner);
    bool pluginEnabled() const { return m_pluginEnabled; }
    void setPluginEnabled(bool enabled);
    Mode mode() const { return m_mode; }
    void setMode(Mode mode);
    bool enabled() const;
    bool clockDirections() const { return m_clockDirections; }
    void setClockDirections(bool clock);
    bool smartAnnouncements() const { return m_smartAnnouncements; }
    void setSmartAnnouncements(bool smart);
    bool directionHaptics() const { return m_directionHaptics; }
    void setDirectionHaptics(bool enabled);
    bool directionAudio() const { return m_directionAudio; }
    void setDirectionAudio(bool enabled);
    int announcementSeconds() const { return m_announcementSeconds; }
    void setAnnouncementSeconds(int seconds);
    static bool isAnnouncementIntervalSupported(int seconds);
    bool automatic() const { return m_automatic; }
    void setAutomatic(bool automatic);
    bool hasTarget() const { return m_target.isValid(); }
    bool headingAvailable() const { return m_heading.has_value(); }
    QStringList status() const;
    Q_INVOKABLE QString requestNavigationHint();
    Q_INVOKABLE void listenToCompass(bool listen);
    void updateHeading(double heading);

signals:
    void settingsChanged();
    void enabledChanged();
    void automaticChanged();
    void statusChanged();
    void announce(const QString &message);
    void directionCueRequested(const QUrl &source);

private:
    void accessibilityActiveChanged(bool active) override;
    QString key(const char *setting) const;
    void loadProfile();
    void updateTarget();
    void updatePosition();
    void updateCompass();
    void updateDirectionFeedback(const QGeoPositionInfo &fix);
    QString targetDirection() const;
    QString relativeDirection(int sector) const;
    int relativeSector(double bearing, double heading) const;
    static QString cardinalDirection(double bearing);
    void resetAnnouncement();

    MapLocation &m_location;
    ApplicationProfiles &m_profiles;
    QSettings &m_settings;
    QPointer<RoutePlanner> m_planner;
    QGeoCoordinate m_target;
    QGeoCoordinate m_feedbackTarget;
    QCompass m_compass;
    QAudioOutput m_directionOutput;
    QMediaPlayer m_directionPlayer;
    std::optional<double> m_heading;
    QElapsedTimer m_announcement;
    int m_lastSector = -1;
    Mode m_mode = System;
    bool m_pluginEnabled = false;
    bool m_accessibilityActive;
    bool m_clockDirections = false;
    bool m_smartAnnouncements = true;
    bool m_directionHaptics = false;
    bool m_directionAudio = false;
    bool m_listenToCompass = false;
    bool m_targetAligned = false;
    int m_announcementSeconds = 10;
    bool m_automatic = false;
};
