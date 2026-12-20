#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/RouteAnnouncements.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::spokenStreetNames()
{
    QCOMPARE(RouteAnnouncements::spokenStreet(QStringLiteral("SR-12"), QStringLiteral("Main Dr."),
                                               QStringLiteral("en_US")),
             QStringLiteral("S R 12; Main Dr"));
    QCOMPARE(RouteAnnouncements::spokenStreet(QString(), QStringLiteral("Straße/West"),
                                               QStringLiteral("en")),
             QStringLiteral("Strasse, West"));
    QCOMPARE(RouteAnnouncements::spokenStreet(QStringLiteral("St 5"), QStringLiteral("Straße"),
                                               QStringLiteral("de")),
             QStringLiteral("S T 5, Straße"));
    QVERIFY(RouteAnnouncements::spokenStreet({}, {}, QStringLiteral("en")).isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.speakStreetNames());
    QVERIFY(planner.speakExitNumbers());
    planner.setSpeakStreetNames(false);
    planner.setSpeakExitNumbers(false);
    planner.setProfile(QStringLiteral("bicycle"));
    QVERIFY(planner.speakExitNumbers());
    QVERIFY(planner.speakStreetNames());
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.speakStreetNames());
    QVERIFY(!restored.speakExitNumbers());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.speakStreetNames());
}

void MapViewTest::explicitSpokenRouteEventsOverrideLegacyEventBits()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/spokenWarnings/car"),
                      int(RoutePlanner::Cameras | RoutePlanner::RouteDeviation));
    settings.setValue(QStringLiteral("navigation/spokenRouteEvents/car"),
                      int(RoutePlanner::RouteRecalculation));

    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("car"));

    QCOMPARE(planner.spokenWarnings(), int(RoutePlanner::Cameras | RoutePlanner::RouteRecalculation));

    // A custom profile with only route events inherits the road warnings.
    settings.setValue(QStringLiteral("navigation/spokenRouteEvents/custom"), int(RoutePlanner::RouteDeviation));
    settings.setValue(QStringLiteral("navigation/keepInforming/custom"), 4);
    planner.setSettings(settings);
    planner.setAutoFollowProfile(QStringLiteral("custom"));
    QCOMPARE(planner.spokenWarnings(), int(RoutePlanner::Cameras | RoutePlanner::RouteDeviation));
    QCOMPARE(planner.keepInforming(), 0);
    planner.setSpokenWarning(RoutePlanner::Tunnels, true);
    QCOMPARE(settings.value(QStringLiteral("navigation/spokenWarnings/custom")).toInt(),
             int(RoutePlanner::Cameras | RoutePlanner::Tunnels));
    QCOMPARE(settings.value(QStringLiteral("navigation/spokenRouteEvents/custom")).toInt(),
             int(RoutePlanner::RouteDeviation));

    // Load independently: missing custom road and event keys fall back separately.
    QSettings freshSettings(directory.filePath(QStringLiteral("fresh.ini")), QSettings::IniFormat);
    freshSettings.setValue(QStringLiteral("navigation/spokenWarnings/car"), int(RoutePlanner::Cameras));
    freshSettings.setValue(QStringLiteral("navigation/spokenRouteEvents/car"), int(RoutePlanner::RouteRecalculation));
    freshSettings.setValue(QStringLiteral("navigation/spokenRouteEvents/eventsOnly"), int(RoutePlanner::RouteDeviation));
    freshSettings.setValue(QStringLiteral("navigation/spokenWarnings/roadsOnly"), int(RoutePlanner::Tunnels));
    RoutePlanner fresh;
    fresh.setSettings(freshSettings);
    fresh.setAutoFollowProfile(QStringLiteral("eventsOnly"));
    QCOMPARE(fresh.spokenWarnings(), int(RoutePlanner::Cameras | RoutePlanner::RouteDeviation));
    fresh.setAutoFollowProfile(QStringLiteral("roadsOnly"));
    QCOMPARE(fresh.spokenWarnings(), int(RoutePlanner::Tunnels | RoutePlanner::RouteRecalculation));
    fresh.setAutoFollowProfile(QStringLiteral("unset"));
    QCOMPARE(fresh.spokenWarnings(), int(RoutePlanner::Cameras | RoutePlanner::RouteRecalculation));
}

void MapViewTest::persistsVoiceProviderPreferences()
{
    QTemporaryDir voiceDir;
    QVERIFY(voiceDir.isValid());
    QSettings voiceSettings(voiceDir.filePath(QStringLiteral("voice.ini")), QSettings::IniFormat);
    RoutePlanner voicePlanner;
    voicePlanner.setSettings(voiceSettings);
    voicePlanner.setAvailableVoiceEngines({QStringLiteral("mock"), QStringLiteral("recorded:en_0.voice.zip")});
    QStringList events;
    connect(&voicePlanner, &RoutePlanner::stopSpeaking, &voicePlanner, [&] {
        events.append(QStringLiteral("stop:") + voiceSettings.value(QStringLiteral("navigation/voiceProvider/car")).toString());
    });
    connect(&voicePlanner, &RoutePlanner::voiceProviderChanged, &voicePlanner,
            [&] { events.append(QStringLiteral("provider")); });
    connect(&voicePlanner, &RoutePlanner::voiceProvidersChanged, &voicePlanner,
            [&] { events.append(QStringLiteral("catalog")); });
    QSignalSpy voiceMutedSpy(&voicePlanner, &RoutePlanner::voiceMutedChanged);
    QSignalSpy voiceProviderSpy(&voicePlanner, &RoutePlanner::voiceProviderChanged);
    QSignalSpy voiceProvidersSpy(&voicePlanner, &RoutePlanner::voiceProvidersChanged);
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceMuted(true);
    QCOMPARE(voiceMutedSpy.count(), 1);
    voicePlanner.setVoiceMuted(true);
    QCOMPARE(voiceMutedSpy.count(), 1);
    voicePlanner.setVoiceProvider(QStringLiteral("disabled"));
    QCOMPARE(events, QStringList({QStringLiteral("stop:"), QStringLiteral("stop:disabled"),
                                  QStringLiteral("provider"), QStringLiteral("catalog")}));
    QCOMPARE(voiceProviderSpy.count(), 1);
    QCOMPARE(voiceProvidersSpy.count(), 1);
    voicePlanner.setVoiceProvider(QStringLiteral("disabled"));
    QCOMPARE(voiceProviderSpy.count(), 1);
    QCOMPARE(voiceProvidersSpy.count(), 1);
    QVERIFY(voicePlanner.voiceMuted());
    voicePlanner.setProfile(QStringLiteral("bicycle"));
    voiceProviderSpy.clear();
    voiceProvidersSpy.clear();
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceProvider(QStringLiteral("mock"));
    QCOMPARE(voiceProviderSpy.count(), 1);
    QCOMPARE(voiceProvidersSpy.count(), 1);
    voicePlanner.setVoiceProvider(QStringLiteral("mock"));
    QCOMPARE(voiceProviderSpy.count(), 1);
    QCOMPARE(voiceProvidersSpy.count(), 1);
    voicePlanner.setVoiceProvider(QStringLiteral("unknown"));
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("mock"));
    QCOMPARE(voiceProviderSpy.count(), 1);
    QCOMPARE(voiceProvidersSpy.count(), 1);
    RoutePlanner voiceRestored;
    voiceRestored.setSettings(voiceSettings);
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("disabled"));
    QVERIFY(voiceRestored.voiceMuted());
    voiceRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("mock"));
    QCOMPARE(voiceRestored.voiceProviders().last().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("mock"));
    voicePlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QCOMPARE(voiceProviderSpy.count(), 2);
    QCOMPARE(voiceProvidersSpy.count(), 2);
    voicePlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QCOMPARE(voiceProviderSpy.count(), 2);
    QCOMPARE(voiceProvidersSpy.count(), 2);
    RoutePlanner recordedRestored;
    recordedRestored.setSettings(voiceSettings);
    recordedRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(recordedRestored.voiceProvider(), QStringLiteral("recorded:en_0.voice.zip"));

    RoutePlanner reentrant;
    QSettings reentrantSettings(voiceDir.filePath(QStringLiteral("reentrant.ini")), QSettings::IniFormat);
    reentrant.setSettings(reentrantSettings);
    reentrant.setAvailableVoiceEngines({QStringLiteral("mock")});
    QStringList nested;
    connect(&reentrant, &RoutePlanner::stopSpeaking, &reentrant, [&] {
        nested.append(QStringLiteral("stop:") + reentrant.voiceProvider());
        if (reentrant.voiceProvider() == QStringLiteral("disabled"))
            reentrant.setVoiceProvider(QStringLiteral("mock"));
    });
    connect(&reentrant, &RoutePlanner::voiceProviderChanged, &reentrant,
            [&] { nested.append(QStringLiteral("provider:") + reentrant.voiceProvider()); });
    connect(&reentrant, &RoutePlanner::voiceProvidersChanged, &reentrant,
            [&] { nested.append(QStringLiteral("catalog:") + reentrant.voiceProvider()); });
    reentrant.setVoiceProvider(QStringLiteral("disabled"));
    QCOMPARE(nested, QStringList({QStringLiteral("stop:disabled"), QStringLiteral("stop:mock"),
                                  QStringLiteral("provider:mock"), QStringLiteral("catalog:mock"),
                                  QStringLiteral("provider:mock"), QStringLiteral("catalog:mock")}));
    QCOMPARE(reentrantSettings.value(QStringLiteral("navigation/voiceProvider/car")).toString(),
             QStringLiteral("mock"));

    QStringList profileEvents;
    connect(&reentrant, &RoutePlanner::stopSpeaking, &reentrant, [&] {
        profileEvents.append(QStringLiteral("stop:") + reentrant.autoFollowProfile());
        if (reentrant.autoFollowProfile() == QStringLiteral("custom"))
            reentrant.setAutoFollowProfile(QStringLiteral("nested"));
    });
    connect(&reentrant, &RoutePlanner::voiceProviderChanged, &reentrant,
            [&] { profileEvents.append(QStringLiteral("provider:") + reentrant.autoFollowProfile()); });
    connect(&reentrant, &RoutePlanner::voiceProvidersChanged, &reentrant,
            [&] { profileEvents.append(QStringLiteral("catalog:") + reentrant.autoFollowProfile()); });
    reentrant.setAutoFollowProfile(QStringLiteral("custom"));
    QCOMPARE(profileEvents, QStringList({QStringLiteral("stop:custom"), QStringLiteral("stop:nested"),
                                        QStringLiteral("provider:nested"), QStringLiteral("catalog:nested"),
                                        QStringLiteral("provider:nested"), QStringLiteral("catalog:nested")}));
}
