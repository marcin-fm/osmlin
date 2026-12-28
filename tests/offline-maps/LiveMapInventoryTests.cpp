#include "offline-maps/inventory/LiveMapInventory.h"

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void MapDownloadsTest::liveInventoryDiscoversPatchesAndTracksTimestamps()
{
    using namespace OfflineMapsTestFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto liveDirectory = directory.filePath(QStringLiteral("live"));
    QVERIFY(QDir().mkpath(liveDirectory));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(fileName), mapBytes));

    LiveMapInventory inventory;
    const auto initial = inventory.refresh(QDir(directory.path()));
    QVERIFY(initial.installed.isEmpty());
    QVERIFY(initial.removed.isEmpty());

    constexpr auto dailyTimestamp = mapTimestamp + 24 * 60 * 60 * 1000;
    const auto dailyPath = QDir(liveDirectory).filePath(QStringLiteral("Monaco_europe_24_01_02.live.obf"));
    QVERIFY(MapDownloadFixtures::writeFile(dailyPath,
        MapDownloadFixtures::liveObf("Monaco_europe_24_01_02", dailyTimestamp)));
    const auto dailyUrl = QUrl::fromLocalFile(dailyPath);
    auto change = inventory.refresh(QDir(directory.path()));
    QVERIFY(change.removed.isEmpty());
    QCOMPARE(change.installed, QList<QUrl>{dailyUrl});
    QCOMPARE(inventory.files(), QList<QUrl>{dailyUrl});
    QCOMPARE(inventory.timestampFor(fileName, QStringLiteral("monaco_europe"), QDir(directory.path())),
             dailyTimestamp);

    change = inventory.refresh(QDir(directory.path()));
    QVERIFY(change.installed.isEmpty());
    QVERIFY(change.removed.isEmpty());

    constexpr auto monthlyTimestamp = dailyTimestamp + 1;
    const auto monthlyPath = QDir(liveDirectory).filePath(QStringLiteral("Monaco_europe_24_01_00.live.obf"));
    const auto monthlyUrl = QUrl::fromLocalFile(monthlyPath);
    QVERIFY(MapDownloadFixtures::writeFile(monthlyPath,
        MapDownloadFixtures::liveObf("Monaco_europe_24_01_00", monthlyTimestamp)));
    change = inventory.refresh(QDir(directory.path()));
    QCOMPARE(change.removed, QList<QUrl>{dailyUrl});
    QCOMPARE(change.installed, QList<QUrl>{monthlyUrl});
    QCOMPARE(inventory.files(), QList<QUrl>{monthlyUrl});
    QCOMPARE(inventory.timestampFor(fileName, QStringLiteral("Monaco_europe"), QDir(directory.path())),
             monthlyTimestamp);

    QVERIFY(QFile::remove(monthlyPath));
    change = inventory.refresh(QDir(directory.path()));
    QCOMPARE(change.removed, QList<QUrl>{monthlyUrl});
    QCOMPARE(change.installed, QList<QUrl>{dailyUrl});
    QCOMPARE(inventory.files(), QList<QUrl>{dailyUrl});
    QCOMPARE(inventory.timestampFor(fileName, QStringLiteral("Monaco_europe"), QDir(directory.path())),
             dailyTimestamp);
}
