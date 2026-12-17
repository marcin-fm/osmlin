#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

using namespace MapDownloadFixtures;
using namespace OfflineMapsTestFixtures;

void MapDownloadsTest::preservesExistingMapOnInvalidArchive()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(path, oldMap));
    const auto entry = MapCatalog::readIndex(catalog()).entries.first();

    const QByteArray invalidArchives[] = {
        archiveBytes("Monaco_europe_2.obf", "incomplete", false),
        archiveBytes("../Monaco_europe_2.obf", mapBytes, false),
        archiveBytes("Monaco_europe_2.obf", QByteArray(mapBytes.size(), 'x'), false),
    };
    for (const auto &archive : invalidArchives) {
        QVERIFY(!archive.isEmpty());
        QVERIFY(writeFile(zipPath, archive));
        auto control = std::make_shared<MapCatalog::InstallControl>();
        QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path(), control).isEmpty());
        QVERIFY(!control->committed);
        QFile map(path);
        QVERIFY(map.open(QIODevice::ReadOnly));
        QCOMPARE(map.readAll(), oldMap);
    }
}

void MapDownloadsTest::preservesExistingMapWhenInstallationCancelled()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.obf", mapBytes, false)));
    const auto entry = MapCatalog::readIndex(catalog()).entries.first();
    auto control = std::make_shared<MapCatalog::InstallControl>();
    QVERIFY(control->cancel());
    QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path(), control).isEmpty());
    QVERIFY(!control->committed);
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), oldMap);
    QCOMPARE(QDir(directory.path()).entryList(QStringList{QStringLiteral(".extract-*")},
                                              QDir::Files | QDir::Hidden).size(), 0);
}
