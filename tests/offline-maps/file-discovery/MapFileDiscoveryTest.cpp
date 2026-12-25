#include "offline-maps/file-discovery/MapFileDiscovery.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class MapFileDiscoveryTest final : public QObject
{
    Q_OBJECT

private slots:
    void discoversReadableMapsAndAppendsLiveMaps();
    void discoversSortedRasterSourcesWithoutSymlinks();
    void validatesElevationContentsAndExcludesSymlinks();
};

namespace {
bool writeFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("fixture") == 7;
}
}

void MapFileDiscoveryTest::discoversReadableMapsAndAppendsLiveMaps()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Alpha.obf"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Guide.travel.obf"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("roads.road.obf"))));
    QVERIFY(QDir(directory.path()).mkdir(QStringLiteral("nested.obf")));

    const auto live = QUrl::fromLocalFile(QStringLiteral("/live/Alpha.live.obf"));
    QCOMPARE(MapFileDiscovery::installedMaps(QDir(directory.path()), {live}),
             (QList<QUrl>{QUrl::fromLocalFile(directory.filePath(QStringLiteral("Alpha.obf"))),
                          QUrl::fromLocalFile(directory.filePath(QStringLiteral("roads.road.obf"))), live}));
}

void MapFileDiscoveryTest::discoversSortedRasterSourcesWithoutSymlinks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("zeta.sqlitedb"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Alpha.sqlitedb"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("ignored.sqlite"))));
    const auto linkPath = directory.filePath(QStringLiteral("linked.sqlitedb"));
    QVERIFY(QFile::link(directory.filePath(QStringLiteral("zeta.sqlitedb")), linkPath));

    const auto sources = MapFileDiscovery::installedRasterSources(QDir(directory.path()));
    QCOMPARE(sources.size(), 2);
    QCOMPARE(sources.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Alpha"));
    QCOMPARE(sources.at(0).toMap().value(QStringLiteral("url")).toUrl(),
             QUrl::fromLocalFile(directory.filePath(QStringLiteral("Alpha.sqlitedb"))));
    QCOMPARE(sources.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("zeta"));
}

void MapFileDiscoveryTest::validatesElevationContentsAndExcludesSymlinks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("valid.tif"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("invalid.tif"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("not-tiff.tiff"))));
    QVERIFY(QFile::link(directory.filePath(QStringLiteral("valid.tif")),
                        directory.filePath(QStringLiteral("linked.tif"))));

    QStringList validated;
    const auto files = MapFileDiscovery::installedElevationFiles(QDir(directory.path()), [&](const QString &path) {
        validated.append(QFileInfo(path).fileName());
        return QFileInfo(path).fileName() == QLatin1String("valid.tif");
    });
    QCOMPARE(validated, (QStringList{QStringLiteral("invalid.tif"), QStringLiteral("valid.tif")}));
    QCOMPARE(files, (QList<QUrl>{QUrl::fromLocalFile(directory.filePath(QStringLiteral("valid.tif")))}));
}

QTEST_GUILESS_MAIN(MapFileDiscoveryTest)
#include "MapFileDiscoveryTest.moc"
