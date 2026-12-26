#include "../MapDownloadsTest.h"
#include "../MapDownloadsTestFixtures.h"

#include <QDateTime>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using MapDownloadFixtures::writeFile;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapBytes;

void MapDownloadsTest::dueUpdatesFinishWithoutSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    MapDownloads downloads(directory.path(), {}, {}, {});
    QVERIFY(downloads.installedMaps().contains(QUrl::fromLocalFile(directory.filePath(fileName))));
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    QSignalSpy scheduleChanged(&downloads, &MapDownloads::liveUpdateScheduleChanged);

    downloads.runDueLiveUpdatesOnce();

    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(scheduleChanged.size(), 0);
    QVERIFY(downloads.activity().isEmpty());
}

void MapDownloadsTest::wifiDeferralRereadsSchedule_data()
{
    QTest::addColumn<bool>("changeSchedule");
    QTest::newRow("provider-changes-schedule") << true;
    QTest::newRow("provider-leaves-schedule-unchanged") << false;
}

void MapDownloadsTest::wifiDeferralRereadsSchedule()
{
    QFETCH(bool, changeSchedule);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto now = QDateTime::currentDateTime();
    const auto originalAnchor = now.addDays(2);
    const auto changedAnchor = now.addDays(4);
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"wifiOnly", true);
    settings.setValue(key + u"next", originalAnchor);
    settings.setValue(key + u"retry", now.addSecs(-60));
    settings.setValue(key + u"retries", 0);
    MapDownloads downloads(directory.path(), {}, {}, {});
    downloads.setSettings(settings);
    int calls = 0;
    downloads.setWifiConnectionProvider([&] {
        ++calls;
        if (changeSchedule) {
            settings.setValue(key + u"next", changedAnchor);
            settings.setValue(key + u"retries", 1);
            settings.setValue(key + u"dailyScheduleGeneration", 1);
        }
        return false;
    });
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    QSignalSpy scheduleChanged(&downloads, &MapDownloads::liveUpdateScheduleChanged);
    const auto before = QDateTime::currentDateTime();

    downloads.runDueLiveUpdatesOnce();

    QTRY_COMPARE(finished.size(), 1);
    const auto after = QDateTime::currentDateTime();
    QCOMPARE(calls, 1);
    QCOMPARE(scheduleChanged.size(), 1);
    QCOMPARE(settings.value(key + u"next").toDateTime(), changeSchedule ? changedAnchor : originalAnchor);
    QCOMPARE(settings.value(key + u"retries").toInt(), changeSchedule ? 2 : 1);
    QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), changeSchedule ? 1 : 0);
    const auto retry = settings.value(key + u"retry").toDateTime();
    QVERIFY(retry >= before.addSecs(3600));
    QVERIFY(retry <= after.addSecs(3600));
    QVERIFY(downloads.activity().isEmpty());
}
