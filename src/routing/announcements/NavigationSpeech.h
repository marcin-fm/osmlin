#pragma once

#include "routing/announcements/RecordedVoice.h"

#include <QObject>
#include <memory>

class ApplicationProfiles;
class MapView;
class NavigationInfo;
class RoutePlanner;
class ScreenWake;
class QTextToSpeech;

// Owns navigation speech backends and the lifecycle shared by recorded and
// synthesized guidance. Point cues intentionally use their separate channel.
class NavigationSpeech final : public QObject
{
public:
    explicit NavigationSpeech(const QString &mapsDirectory, QObject *parent = nullptr);
    ~NavigationSpeech() override;
    void attach(RoutePlanner *planner, NavigationInfo *navigationInfo, ApplicationProfiles *profiles,
                ScreenWake *screenWake, MapView *map);
    void refreshProviders();
    void connectSignals(QObject *context);

private:
    void speak(const QString &text);
    void initializeSpeech(const QString &provider);
    void stop();
    void providerChanged();

    RoutePlanner *m_planner = nullptr;
    NavigationInfo *m_navigationInfo = nullptr;
    ApplicationProfiles *m_profiles = nullptr;
    ScreenWake *m_screenWake = nullptr;
    MapView *m_map = nullptr;
    RecordedVoice m_recordedVoice;
    std::unique_ptr<QTextToSpeech> m_speech;
    bool m_speechInitialized = false;
};
