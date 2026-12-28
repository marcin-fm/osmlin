#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"

#include <QDateTime>
#include <QDataStream>
#include <QFile>
#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QUrl>

using MapDownloadFixtures::archiveBytes;
using MapDownloadFixtures::liveIndexEntry;
using MapDownloadFixtures::liveObf;
using MapDownloadFixtures::writeFile;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::catalog;
using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;
using OfflineMapsTestFixtures::mapWithDate;

namespace {

bool blockWeeklySettingsWrites = false;
int rejectedWeeklySettingsWrites = 0;
int acceptedWeeklySettingsWrites = 0;

bool readWeeklySettings(QIODevice &device, QSettings::SettingsMap &map)
{
    QDataStream stream(&device);
    stream >> map;
    return stream.status() == QDataStream::Ok;
}

bool writeWeeklySettings(QIODevice &device, const QSettings::SettingsMap &map)
{
    if (blockWeeklySettingsWrites
        && map.value(QStringLiteral("liveUpdates/monaco_europe/weeklyScheduleGeneration")).toInt() == 1) {
        ++rejectedWeeklySettingsWrites;
        return false;
    }
    QDataStream stream(&device);
    stream << map;
    if (stream.status() != QDataStream::Ok)
        return false;
    ++acceptedWeeklySettingsWrites;
    return true;
}
}

void MapDownloadsTest::scheduleSignalCanDeletePreferencesOwner()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    auto *downloads = new MapDownloads(directory.path(), {}, {}, {});
    downloads->setSettings(settings);
    QPointer<MapDownloads> guard(downloads);
    int signalCount = 0;
    connect(downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        ++signalCount;
        delete downloads;
    });
    downloads->setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
    QVERIFY(!guard);
    QCOMPARE(signalCount, 1);
    QCOMPARE(settings.value(QStringLiteral("liveUpdates/monaco_europe/frequency")).toInt(), int(LiveUpdateSchedule::Daily));
}

void MapDownloadsTest::scheduleSignalCanDeleteDueOwner()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("liveUpdates/monaco_europe/frequency"), int(LiveUpdateSchedule::Daily));
    settings.setValue(QStringLiteral("liveUpdates/monaco_europe/wifiOnly"), true);
    auto *downloads = new MapDownloads(directory.path(), {}, {}, {});
    downloads->setSettings(settings);
    downloads->setWifiConnectionProvider([] { return false; });
    QPointer<MapDownloads> guard(downloads);
    int signalCount = 0;
    connect(downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        ++signalCount;
        delete downloads;
    });
    downloads->runDueLiveUpdatesOnce();
    QTRY_VERIFY(!guard);
    QCOMPARE(signalCount, 1);
    QCOMPARE(settings.value(QStringLiteral("liveUpdates/monaco_europe/retries")).toInt(), 1);
}

void MapDownloadsTest::scheduleSignalCanDeleteFinishingOwner()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    auto *downloads = new MapDownloads(directory.path(), {}, {}, {});
    downloads->setSettings(settings);
    QPointer<MapDownloads> guard(downloads);
    int signalCount = 0;
    connect(downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        ++signalCount;
        delete downloads;
    });
    downloads->updateLive(fileName);
    QVERIFY(!guard);
    QCOMPARE(signalCount, 1);
}

void MapDownloadsTest::scheduleSignalCanDeleteOwnerDuringTransferCompletion()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto patch = liveObf("Monaco_europe", mapTimestamp + 60000);
    const auto compressed = archiveBytes("patch.obf", patch, true);
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_01",
        compressed.size(), patch.size(), mapTimestamp + 60000) + "</updates>"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"wifiOnly", true);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-60));
    const auto url = QUrl::fromLocalFile(feed);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1/download").arg(server.serverPort()));
    auto *downloads = new MapDownloads(directory.path(), url, endpoint, url);
    QPointer<MapDownloads> guard(downloads);
    downloads->setWifiConnectionProvider([] { return true; });
    QStringList events;
    connect(downloads, &MapDownloads::transferFinished, this, [&](const QString &) {
        events.append(QStringLiteral("transferFinished"));
    });
    connect(downloads, &MapDownloads::stateChanged, this, [&] {
        events.append(QStringLiteral("stateChanged"));
    });
    connect(downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        events.append(QStringLiteral("scheduleChanged"));
        delete downloads;
        events.append(QStringLiteral("destroyed"));
    });
    downloads->setSettings(settings);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    const auto request = socket->readLine().trimmed();
    QVERIFY(request.startsWith("GET /download?"));
    QVERIFY(request.contains("aosmc=yes"));
    QVERIFY(guard);
    QVERIFY(!downloads->activity().isEmpty());
    QVERIFY(!events.contains(QStringLiteral("scheduleChanged")));
    socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_VERIFY(!guard);
    QCOMPARE(events.last(), QStringLiteral("destroyed"));
    QCOMPARE(events.count(QStringLiteral("scheduleChanged")), 1);
    QVERIFY(!events.contains(QStringLiteral("transferFinished")));
    QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("live/Monaco_europe_24_01_01.live.obf"))));
}

void MapDownloadsTest::dueScheduleSignalCanReplaceSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const auto second = QStringLiteral("France_europe.obf");
    QVERIFY(writeFile(directory.filePath(second), mapBytes));
    QSettings first(directory.filePath(QStringLiteral("first.ini")), QSettings::IniFormat);
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    for (auto *settings : {&first, &replacement}) {
        for (const auto &region : {QStringLiteral("france_europe"), QStringLiteral("monaco_europe")}) {
            const auto key = QStringLiteral("liveUpdates/") + region + u'/';
            settings->setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
            settings->setValue(key + u"wifiOnly", true);
        }
    }
    MapDownloads downloads(directory.path(), {}, {}, {});
    downloads.setSettings(first);
    downloads.setWifiConnectionProvider([] { return false; });
    int signalCount = 0;
    connect(&downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        if (++signalCount == 1)
            downloads.setSettings(replacement);
    });
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(signalCount, 2);
    const auto firstRetries = first.value(QStringLiteral("liveUpdates/france_europe/retries")).toInt()
        + first.value(QStringLiteral("liveUpdates/monaco_europe/retries")).toInt();
    const auto replacementRetries = replacement.value(QStringLiteral("liveUpdates/france_europe/retries")).toInt()
        + replacement.value(QStringLiteral("liveUpdates/monaco_europe/retries")).toInt();
    QCOMPARE(firstRetries, 1);
    QCOMPARE(replacementRetries, 1);
}

void MapDownloadsTest::scheduleSignalCanChangePreferencesAgain()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), {}, {}, {});
    downloads.setSettings(settings);
    QList<int> frequencies;
    connect(&downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        frequencies.append(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("frequency")).toInt());
        if (frequencies.size() == 1)
            downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
    });
    downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
    QCOMPARE(frequencies, (QList<int>{int(LiveUpdateSchedule::Daily), int(LiveUpdateSchedule::Weekly)}));
    QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("frequency")).toInt(),
             int(LiveUpdateSchedule::Weekly));
    QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("timeOfDay")).toInt(),
             int(LiveUpdateSchedule::Night));
}

void MapDownloadsTest::checksDueLiveMapsAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QDateTime due;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy state(&downloads, &MapDownloads::stateChanged);
        downloads.setLiveUpdatePreferences(QStringLiteral("../Escape.obf"), 1, 0, false);
        QVERIFY(settings.allKeys().isEmpty());
        downloads.setLiveUpdatePreferences(fileName, 2, 0, false);
        const auto first = settings.value(key + u"next").toDateTime();
        QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("frequency")).toInt(), 2);
        const auto next = settings.value(key + u"next").toDateTime();
        QCOMPARE(next, first);
        QCOMPARE(next.time().hour(), 8);
        QVERIFY(next > QDateTime::currentDateTime());
        due = QDateTime::currentDateTime().addSecs(-1);
        settings.setValue(key + u"next", due);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy state(&downloads, &MapDownloads::stateChanged);
        QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), due.addSecs(24 * 3600));
        downloads.setLiveUpdatePreferences(fileName, 0, 0, false);
        QVERIFY(!settings.value(key + u"next").toDateTime().isValid());
    }
}

void MapDownloadsTest::normalizesMalformedLivePreferencesPerRegion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto controlKey = QStringLiteral("liveUpdates/france_europe/");
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("liveUpdates/enabled"), false);
    settings.setValue(key + u"frequency", 99);
    settings.setValue(key + u"timeOfDay", -1);
    settings.setValue(key + u"wifiOnly", true);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addDays(1));
    settings.setValue(controlKey + u"frequency", int(LiveUpdateSchedule::Weekly));
    settings.setValue(controlKey + u"timeOfDay", int(LiveUpdateSchedule::Morning));
    settings.setValue(controlKey + u"wifiOnly", false);

    MapDownloads downloads(directory.path(), {}, {}, {});
    downloads.setSettings(settings);

    const auto malformed = downloads.liveUpdatePreferences(fileName);
    QCOMPARE(malformed.value(QStringLiteral("frequency")).toInt(), int(LiveUpdateSchedule::Off));
    QCOMPARE(malformed.value(QStringLiteral("timeOfDay")).toInt(), int(LiveUpdateSchedule::Night));
    QVERIFY(malformed.value(QStringLiteral("wifiOnly")).toBool());
    QVERIFY(!malformed.value(QStringLiteral("nextCheck")).toDateTime().isValid());

    const auto control = downloads.liveUpdatePreferences(QStringLiteral("France_europe.obf"));
    QCOMPARE(control.value(QStringLiteral("frequency")).toInt(), int(LiveUpdateSchedule::Weekly));
    QCOMPARE(control.value(QStringLiteral("timeOfDay")).toInt(), int(LiveUpdateSchedule::Morning));
    QVERIFY(!control.value(QStringLiteral("wifiOnly")).toBool());
}

void MapDownloadsTest::weeklyInitialScheduleSurvivesRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QDateTime first;
    QDateTime immediate;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setAutomaticLiveUpdates(false);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, true);
        first = settings.value(key + u"next").toDateTime();
        immediate = settings.value(key + u"retry").toDateTime();
        QVERIFY(immediate.isValid());
        QCOMPARE(first.date(), immediate.date().addDays(1));
        QCOMPARE(first.time(), QTime(8, immediate.time().minute(), immediate.time().second(), immediate.time().msec()));
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        QCOMPARE(settings.value(key + u"next").toDateTime(), first);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), immediate);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false);
        QCOMPARE(settings.value(key + u"next").toDateTime(), first);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), immediate);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
        QCOMPARE(settings.value(key + u"next").toDateTime().time().hour(), 21);
        QVERIFY(settings.value(key + u"retry").toDateTime().isValid());
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        const auto saved = QDateTime::currentDateTime().addDays(6);
        settings.setValue(key + u"next", saved);
        settings.remove(key + u"retry");
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        const auto saved = settings.value(key + u"next").toDateTime();
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
        QCOMPARE(settings.value(key + u"next").toDateTime(), saved);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
        QCOMPARE(settings.value(key + u"next").toDateTime().time().hour(), 8);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        QVERIFY(!settings.contains(key + u"weeklyScheduleGeneration"));
        QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
    }
}

void MapDownloadsTest::dailyFailureAndLegacyMigrationSurviveRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto due = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
        settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
        settings.setValue(key + u"wifiOnly", true);
        settings.setValue(key + u"next", due);
        settings.sync();
    }
    QDateTime regular;
    QDateTime retry;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setWifiConnectionProvider([] { return false; });
        const auto before = QDateTime::currentDateTime();
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        const auto after = QDateTime::currentDateTime();
        regular = settings.value(key + u"next").toDateTime();
        retry = settings.value(key + u"retry").toDateTime();
        const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, true};
        QVERIFY(regular == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                || regular == LiveUpdateSchedule::nextRegularCheck(after, preferences));
        QVERIFY(retry >= before.addSecs(3600) && retry <= after.addSecs(3600));
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setWifiConnectionProvider([] { return false; });
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    }
}

void MapDownloadsTest::verifyDelayedAlarmKeepsAnchorAfterRestart(
    LiveUpdateSchedule::Frequency frequency, const QDateTime &anchor,
    const QDateTime &expected, const QString &generationKey)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(frequency));
        settings.setValue(key + u"next", anchor);
        if (!generationKey.isEmpty())
            settings.setValue(key + generationKey, 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), expected);
        if (frequency == LiveUpdateSchedule::Hourly)
            QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
        settings.sync();
        if (frequency == LiveUpdateSchedule::Daily)
            QCOMPARE(settings.status(), QSettings::NoError);
    }
    QSettings restored(settingsPath, QSettings::IniFormat);
    QCOMPARE(restored.value(key + u"next").toDateTime(), expected);
    if (frequency == LiveUpdateSchedule::Daily)
        QCOMPARE(restored.value(key + generationKey).toInt(), 1);
}

void MapDownloadsTest::delayedDailyAlarmKeepsAnchorAfterRestart()
{
    const auto anchor = QDateTime::currentDateTime().addSecs(-2 * 86400 - 60);
    const auto expected = anchor.addSecs(3 * 86400);
    verifyDelayedAlarmKeepsAnchorAfterRestart(
        LiveUpdateSchedule::Daily, anchor, expected, QStringLiteral("dailyScheduleGeneration"));
}

void MapDownloadsTest::delayedHourlyAlarmKeepsAnchorAfterRestart()
{
    const auto anchor = QDateTime::currentDateTime().addSecs(-2 * 3600 - 30);
    const auto expected = anchor.addSecs(3 * 3600);
    verifyDelayedAlarmKeepsAnchorAfterRestart(LiveUpdateSchedule::Hourly, anchor, expected);
}

void MapDownloadsTest::delayedWeeklyAlarmKeepsAnchorAfterRestart()
{
    const auto anchor = QDateTime::currentDateTime().addDays(-16);
    const auto expected = anchor.addSecs(21 * 24 * 3600);
    verifyDelayedAlarmKeepsAnchorAfterRestart(
        LiveUpdateSchedule::Weekly, anchor, expected, QStringLiteral("weeklyScheduleGeneration"));
}

void MapDownloadsTest::upgradesLegacyWeeklySchedules()
{
    for (const bool immediate : {true, false}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto feed = directory.filePath(QStringLiteral("live.xml"));
        QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
        QVERIFY(writeFile(feed, "<updates/>"));
        const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
        const auto key = QStringLiteral("liveUpdates/monaco_europe/");
        const auto due = QDateTime::currentDateTime().addSecs(immediate ? -10 : -16 * 86400);
        const auto retry = due.addSecs(immediate ? 0 : 3600);
        {
            QSettings old(settingsPath, QSettings::IniFormat);
            old.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
            old.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
            old.setValue(key + u"next", due);
            if (!immediate) {
                old.setValue(key + u"retry", retry);
                old.setValue(key + u"retries", 1);
            }
            old.sync();
            QCOMPARE(old.status(), QSettings::NoError);
        }
        {
            QSettings settings(settingsPath, QSettings::IniFormat);
            const auto url = QUrl::fromLocalFile(feed);
            MapDownloads downloads(directory.path(), url, url, url);
            downloads.setSettings(settings);
            QCOMPARE(settings.value(key + u"next").toDateTime(), due);
            QCOMPARE(settings.value(key + u"retries").toInt(), immediate ? 0 : 1);
            if (!immediate)
                QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
            const auto before = QDateTime::currentDateTime();
            QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
            downloads.runDueLiveUpdatesOnce();
            QTRY_COMPARE(finished.size(), 1);
            QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
            const auto after = QDateTime::currentDateTime();
            const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false};
            const auto next = settings.value(key + u"next").toDateTime();
            QVERIFY(next == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                    || next == LiveUpdateSchedule::nextRegularCheck(after, preferences));
            QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
            QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
            settings.sync();
        }
        QSettings restored(settingsPath, QSettings::IniFormat);
        QCOMPARE(restored.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    }
}

void MapDownloadsTest::weeklyMigrationRetriesSettingsWrite()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto format = QSettings::registerFormat(QStringLiteral("weekly-test"),
                                                   readWeeklySettings, writeWeeklySettings);
    QVERIFY(format != QSettings::InvalidFormat);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.weekly-test"));
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    blockWeeklySettingsWrites = false;
    rejectedWeeklySettingsWrites = 0;
    acceptedWeeklySettingsWrites = 0;
    QSettings settings(settingsPath, format);
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
    settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-10));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QFile disk(settingsPath);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto originalBytes = disk.readAll();
    QVERIFY(!originalBytes.isEmpty());
    disk.close();

    blockWeeklySettingsWrites = true;
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    QTRY_VERIFY_WITH_TIMEOUT(rejectedWeeklySettingsWrites > 0, 10000);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    const auto migratedNext = settings.value(key + u"next").toDateTime();
    QVERIFY(migratedNext.isValid());
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();

    const auto rejectedBeforeRetry = rejectedWeeklySettingsWrites;
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(rejectedWeeklySettingsWrites > rejectedBeforeRetry);
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"next").toDateTime(), migratedNext);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();
    settings.setValue(key + u"wifiOnly", true);
    const auto writesBeforeRecovery = acceptedWeeklySettingsWrites;
    blockWeeklySettingsWrites = false;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 2);
    QVERIFY(acceptedWeeklySettingsWrites > writesBeforeRecovery);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QSettings::SettingsMap persisted;
    QVERIFY(readWeeklySettings(disk, persisted));
    QCOMPARE(persisted.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    QCOMPARE(persisted.value(key + u"next").toDateTime(), migratedNext);
    QCOMPARE(persisted.value(key + u"wifiOnly").toBool(), true);
    QTRY_VERIFY(downloads.error().isEmpty());
    QVERIFY(!downloads.dueLiveUpdatesFailed());
}

void MapDownloadsTest::wifiPreferenceRetriesSettingsWrite()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto format = QSettings::registerFormat(QStringLiteral("wifi-test"), readWeeklySettings, writeWeeklySettings);
    QVERIFY(format != QSettings::InvalidFormat);
    const auto path = directory.filePath(QStringLiteral("settings.wifi-test"));
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    blockWeeklySettingsWrites = false;
    QSettings settings(path, format);
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
    settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
    settings.setValue(key + u"weeklyScheduleGeneration", 1);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addDays(7));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QFile disk(path);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto originalBytes = disk.readAll();
    disk.close();
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    const auto originalNext = settings.value(key + u"next").toDateTime();
    blockWeeklySettingsWrites = true;
    downloads.setLiveUpdatePreferences(fileName, int(LiveUpdateSchedule::Weekly), int(LiveUpdateSchedule::Morning), true);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"next").toDateTime(), originalNext);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    const auto rejected = rejectedWeeklySettingsWrites;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(rejectedWeeklySettingsWrites > rejected);
    QVERIFY(downloads.dueLiveUpdatesFailed());
    const auto accepted = acceptedWeeklySettingsWrites;
    blockWeeklySettingsWrites = false;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 2);
    QVERIFY(acceptedWeeklySettingsWrites > accepted);
    QTRY_VERIFY(downloads.error().isEmpty());
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QSettings::SettingsMap persisted;
    QVERIFY(readWeeklySettings(disk, persisted));
    QCOMPARE(persisted.value(key + u"wifiOnly").toBool(), true);
    QCOMPARE(persisted.value(key + u"next").toDateTime(), originalNext);
}

void MapDownloadsTest::nativeSettingsSharePendingWrites()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.conf"));
    const auto anchor = QDateTime::currentDateTimeUtc().addDays(7);
    QSettings original(path, QSettings::NativeFormat);
    original.setValue(QStringLiteral("liveUpdates/region/next"), anchor);
    original.setValue(QStringLiteral("liveUpdates/region/wifiOnly"), true);
    QSettings attempt(original.fileName(), original.format());
    attempt.sync();
    QCOMPARE(attempt.status(), QSettings::NoError);
    QFile disk(path);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto contents = disk.readAll();
    QVERIFY(contents.contains("wifiOnly=true"));
    QVERIFY(contents.contains("next="));
    disk.close();
    QSettings restored(path, QSettings::NativeFormat);
    QCOMPARE(restored.value(QStringLiteral("liveUpdates/region/next")).toDateTime(), anchor);
    QCOMPARE(restored.value(QStringLiteral("liveUpdates/region/wifiOnly")).toBool(), true);
}

void MapDownloadsTest::upgradesLegacyWeeklyMissingAlarm_data()
{
    QTest::addColumn<bool>("zero");
    QTest::newRow("missing") << false;
    QTest::newRow("integer-zero") << true;
}

void MapDownloadsTest::upgradesLegacyWeeklyMissingAlarm()
{
    QFETCH(bool, zero);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
        settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
        if (zero)
            settings.setValue(key + u"next", 0);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QDateTime next;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QVERIFY(!settings.value(key + u"next").toDateTime().isValid());
        QVERIFY(!settings.contains(key + u"weeklyScheduleGeneration"));
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        const auto before = QDateTime::currentDateTime();
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        const auto after = QDateTime::currentDateTime();
        const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false};
        next = settings.value(key + u"next").toDateTime();
        QVERIFY(next == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                || next == LiveUpdateSchedule::nextRegularCheck(after, preferences));
        QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings restored(settingsPath, QSettings::IniFormat);
        QCOMPARE(restored.value(key + u"next").toDateTime(), next);
        QCOMPARE(restored.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    }
}

void MapDownloadsTest::elapsedWeeklyRetryRunsAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto regular = QDateTime::currentDateTime().addDays(3);
    const auto retry = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
        settings.setValue(key + u"next", regular);
        settings.setValue(key + u"retry", retry);
        settings.setValue(key + u"retries", 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("nextCheck")).toDateTime(), retry);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("nextCheck")).toDateTime(), regular);
        QVERIFY(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("lastSuccessful")).toDateTime().isValid());
    }
}

void MapDownloadsTest::manualWeeklyCheckPreservesPendingAlarm()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.setAutomaticLiveUpdates(false);
    downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false);
    const auto first = settings.value(key + u"next").toDateTime();
    QVERIFY(first.isValid());
    QVERIFY(settings.value(key + u"retry").toDateTime().isValid());
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.updateLive(fileName);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(settings.value(key + u"next").toDateTime(), first);
    QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
    QCOMPARE(settings.value(key + u"retries").toInt(), 0);
}

void MapDownloadsTest::pausesAutomaticLiveUpdatesAcrossRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto due = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QVERIFY(downloads.automaticLiveUpdates());
        downloads.setAutomaticLiveUpdates(false);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
        settings.setValue(key + u"next", due);
        settings.sync();
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    QVERIFY(!downloads.automaticLiveUpdates());
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(settings.value(key + u"next").toDateTime(), due);
    QVERIFY(!settings.value(key + u"lastSuccessful").toDateTime().isValid());

    QSignalSpy transfer(&downloads, &MapDownloads::stateChanged);
    downloads.updateLive(fileName);
    QTRY_VERIFY(transfer.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY(settings.value(key + u"lastSuccessful").toDateTime().isValid());
    const auto next = settings.value(key + u"next").toDateTime();
    QVERIFY(next > due);
    settings.setValue(key + u"next", due);
    downloads.setAutomaticLiveUpdates(true);
    QTRY_COMPARE(settings.value(key + u"next").toDateTime(), next);
}

void MapDownloadsTest::wifiRestrictionRetriesPerRegionAndAllowsManualChecks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const QString other = QStringLiteral("France_europe.obf");
    QVERIFY(writeFile(directory.filePath(other), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto blocked = QStringLiteral("liveUpdates/france_europe/");
    const auto allowed = QStringLiteral("liveUpdates/monaco_europe/");
    const auto past = QDateTime::currentDateTime().addSecs(-60);
    for (const auto &key : {blocked, allowed}) {
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
        settings.setValue(key + u"next", past);
    }
    settings.setValue(blocked + u"wifiOnly", true);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setWifiConnectionProvider([] { return false; });
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.setSettings(settings);
    QTRY_COMPARE(settings.value(blocked + u"retries").toInt(), 1);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QCOMPARE(settings.value(allowed + u"retries").toInt(), 0);
    QVERIFY(settings.value(allowed + u"next").toDateTime() > past);
    QVERIFY(settings.value(blocked + u"retry").toDateTime() > QDateTime::currentDateTime());
    const auto successfulKey = QStringLiteral("lastSuccessful");
    const auto nextKey = QStringLiteral("nextCheck");
    const auto deferred = downloads.liveUpdatePreferences(other);
    QVERIFY(!deferred.value(successfulKey).toDateTime().isValid());
    QCOMPARE(deferred.value(nextKey).toDateTime(), settings.value(blocked + u"retry").toDateTime());
    QVERIFY(downloads.liveUpdatePreferences(fileName).value(successfulKey).toDateTime().isValid());
    downloads.updateLive(other);
    QTRY_VERIFY(state.size() >= 4 && downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(settings.value(blocked + u"retries").toInt(), 0);
    settings.sync();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    MapDownloads reopened(directory.path(), url, url, url);
    reopened.setSettings(reopenedSettings);
    const auto recovered = reopened.liveUpdatePreferences(other);
    QVERIFY(recovered.value(successfulKey).toDateTime().isValid());
    QCOMPARE(recovered.value(nextKey).toDateTime(), reopenedSettings.value(blocked + u"next").toDateTime());
}

void MapDownloadsTest::wifiLossAfterLiveIndexStopsScheduledDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto patch = liveObf("Monaco_europe", mapTimestamp + 60000);
    const auto compressed = archiveBytes("patch.obf", patch, true);
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_01",
        compressed.size(), patch.size(), mapTimestamp + 60000) + "</updates>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"wifiOnly", true);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-60));
    int calls = 0;
    MapDownloads downloads(directory.path(), url, QUrl::fromLocalFile(directory.filePath("missing.gz")), url);
    downloads.setWifiConnectionProvider([&calls] { return ++calls == 1; });
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.setSettings(settings);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("Wi-Fi")));
    QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(settings.value(key + u"retry").toDateTime() > QDateTime::currentDateTime());
    QFile base(directory.filePath(fileName));
    QVERIFY(base.open(QIODevice::ReadOnly));
    QCOMPARE(base.readAll(), mapBytes);
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("live/Monaco_europe_24_01_01.live.obf"))));
}

void MapDownloadsTest::cancelledLiveCheckIsRetried()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    const auto regular = QDateTime::currentDateTime().addDays(1);
    settings.setValue(key + u"next", regular);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.updateLive(fileName);
    QVERIFY(downloads.canCancel());
    downloads.cancel();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
    QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(settings.value(key + u"retry").toDateTime() > QDateTime::currentDateTime());
    QVERIFY(downloads.error().isEmpty());
}

void MapDownloadsTest::earlyLiveFailureAfterCancellationIsRetried()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"next", QDateTime::currentDateTime().addDays(1));
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.updateLive(fileName);
    downloads.cancel();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(QFile::remove(directory.filePath(fileName)));
    downloads.updateLive(fileName);
    QVERIFY(downloads.error().contains(QStringLiteral("Install the base map")));
    QCOMPARE(settings.value(key + u"retries").toInt(), 2);
}

void MapDownloadsTest::meteredDeclineResumesOneShotCheck()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setMeteredConnectionProvider([] { return true; });
    QSignalSpy warning(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QCOMPARE(finished.size(), 0);
    downloads.confirmMeteredDownload(presentations.metered, false);
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
}
