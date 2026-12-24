#include <OsmAndCore/Utilities.h>

#include "../MapDownloadsTest.h"
#include "../MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace MapDownloadFixtures;

void MapDownloadsTest::warnsBeforeFirstTrackDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto tracks = directory.filePath(QStringLiteral("tracks"));
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const auto xml = QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" contentSize=\"")
        + QByteArray::number(gpx.size()) + "\" containerSize=\"" + QByteArray::number(gpx.size())
        + "\"/></osmand_regions>";
    QVERIFY(writeFile(source, gpx));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml", xml, true)));
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(source));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    downloads.setSettings(settings);
    QStringList checked;
    qint64 available = gpx.size() * 2;
    downloads.setAvailableSpaceProvider([&](const QString &path) {
        checked.append(path);
        return QDir(path).exists() ? available : qint64(-1);
    });
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.itemDetails(QStringLiteral("test.gpx")).value(QStringLiteral("archiveName")).toString(),
             QStringLiteral("test.gpx"));
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 1);
    QCOMPARE(QDir::cleanPath(checked.constLast()), directory.path());
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(!QDir(tracks).exists());
    downloads.confirmLowSpaceDownload(presentations.lowSpace, false);
    QVERIFY(!QDir(tracks).exists());
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 2);
    downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(QDir::cleanPath(checked.constLast()), tracks);
    QFile installed(QDir(tracks).filePath(QStringLiteral("test.gpx")));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
}

void MapDownloadsTest::checksFirstTrackDestinationAncestor()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto existing = directory.filePath(QStringLiteral("parent"));
    QVERIFY(QDir().mkpath(existing));
    const auto maps = directory.filePath(QStringLiteral("parent/missing/maps"));
    const auto tracks = directory.filePath(QStringLiteral("parent/missing/tracks"));
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const QByteArray xml("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" "
                         "contentSize=\"100\" containerSize=\"100\"/></osmand_regions>");
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml", xml, true)));
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalogPath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QStringList checked;
    downloads.setAvailableSpaceProvider([&](const QString &path) {
        checked.append(QDir::cleanPath(path));
        return qint64(200);
    });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.itemDetails(QStringLiteral("test.gpx")).value(QStringLiteral("archiveName")).toString(),
             QStringLiteral("test.gpx"));
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 1);
    QVERIFY(!checked.isEmpty());
    QCOMPARE(checked.constLast(), existing);
    QVERIFY(!QDir(tracks).exists());
    QVERIFY(!QDir(directory.filePath(QStringLiteral("parent/missing"))).exists());
    downloads.confirmLowSpaceDownload(presentations.lowSpace, false);
    QVERIFY(QDir().mkpath(tracks));
    checked.clear();
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 2);
    QVERIFY(!checked.isEmpty());
    QCOMPARE(checked.constLast(), tracks);
}

void MapDownloadsTest::firstTrackHardFailureAndPrecedence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    const auto tracks = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(maps));
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"><name>Test</name></wpt></gpx>");
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto xml = QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" contentSize=\"")
        + QByteArray::number(gpx.size()) + "\" containerSize=\"" + QByteArray::number(gpx.size())
        + "\"/></osmand_regions>";
    QVERIFY(writeFile(source, gpx));
    QVERIFY(writeFile(index, archiveBytes("index.xml", xml, true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(source));
    downloads.setSettings(settings);
    qint64 available = 0;
    downloads.setAvailableSpaceProvider([&](const QString &) { return available; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto id = QStringLiteral("test.gpx");
    const auto journal = directory.filePath(QStringLiteral("markers.json.gpx-journal"));
    QVERIFY(writeFile(journal, "pending"));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("needs recovery")));
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(QFile::remove(journal));
    QVERIFY(QDir().mkpath(tracks));
    const auto target = QDir(tracks).filePath(id);
    QVERIFY(writeFile(target, "existing"));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("already has this name")));
    QVERIFY(QFile::remove(target));
    QVERIFY(QDir().rmdir(tracks));
    const auto other = directory.filePath(QStringLiteral("other"));
    QVERIFY(QDir().mkpath(other));
    QVERIFY(QFile::link(other, tracks));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("Could not create")));
    QVERIFY(QFile::remove(tracks));
    downloads.download(id);
    QCOMPARE(downloads.error(), QStringLiteral("test: Not enough space!\n0.00 MB is needed temporarily, 0.00 MB permanently.\n(Only 0.00 MB available.)"));
    QCOMPARE(downloads.recoverableDownload(), id);
    available = 20 * 1024 * 1024;
    QVERIFY(downloads.retryRecoverableDownload());
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QFile installed(target);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
}
