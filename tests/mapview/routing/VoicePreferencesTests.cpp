#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/RouteAnnouncements.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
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
    QVERIFY(planner.speakStreetNames());
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.speakStreetNames());
    QVERIFY(!restored.speakExitNumbers());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.speakStreetNames());
}

void MapViewTest::persistsVoiceProviderPreferences()
{
    QTemporaryDir voiceDir;
    QVERIFY(voiceDir.isValid());
    QSettings voiceSettings(voiceDir.filePath(QStringLiteral("voice.ini")), QSettings::IniFormat);
    RoutePlanner voicePlanner;
    voicePlanner.setSettings(voiceSettings);
    voicePlanner.setAvailableVoiceEngines({QStringLiteral("mock"), QStringLiteral("recorded:en_0.voice.zip")});
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceMuted(true);
    voicePlanner.setVoiceProvider(QStringLiteral("disabled"));
    QVERIFY(voicePlanner.voiceMuted());
    voicePlanner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceProvider(QStringLiteral("mock"));
    voicePlanner.setVoiceProvider(QStringLiteral("unknown"));
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("mock"));
    RoutePlanner voiceRestored;
    voiceRestored.setSettings(voiceSettings);
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("disabled"));
    QVERIFY(voiceRestored.voiceMuted());
    voiceRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("mock"));
    QCOMPARE(voiceRestored.voiceProviders().last().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("mock"));
    voicePlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    RoutePlanner recordedRestored;
    recordedRestored.setSettings(voiceSettings);
    recordedRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(recordedRestored.voiceProvider(), QStringLiteral("recorded:en_0.voice.zip"));
}
