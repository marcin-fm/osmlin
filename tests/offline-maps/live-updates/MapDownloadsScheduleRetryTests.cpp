#include "../MapDownloadsTest.h"
#include "../MapDownloadsTestFixtures.h"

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
