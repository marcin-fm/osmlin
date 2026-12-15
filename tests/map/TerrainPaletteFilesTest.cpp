#include "map/TerrainPaletteFiles.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {
bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
}

class TerrainPaletteFilesTest : public QObject {
    Q_OBJECT
private slots:
    void catalogRequiresValidOrderedCompanions();
    void selectionRespectsReservedNamesAndDirectoryMembership();
    void preservesTextAndRejectsInvalidWrites();
    void enforcesFileSizeLimit();
};

void TerrainPaletteFilesTest::catalogRequiresValidOrderedCompanions()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QDir dir(temp.path());
    const QStringList prefixes{QStringLiteral("hillshade_main_"), QStringLiteral("hillshade_color_")};
    const QByteArray valid("# comment\n0,1,2,3,4,metadata\nNV 255 0 1\n");
    QVERIFY(put(dir.filePath("hillshade_main_test_one.txt"), valid));
    QVERIFY(TerrainPaletteFiles::catalog(dir, prefixes, false).isEmpty());
    QVERIFY(put(dir.filePath("hillshade_color_test_one.txt"), valid));
    const auto files = TerrainPaletteFiles::files(dir, prefixes, QStringLiteral("test_one"), false);
    QCOMPARE(files, (QStringList{dir.filePath("hillshade_main_test_one.txt"),
                                 dir.filePath("hillshade_color_test_one.txt")}));
    const auto catalog = TerrainPaletteFiles::catalog(dir, prefixes, false);
    QCOMPARE(catalog.size(), 1);
    QCOMPARE(catalog.first().toMap().value("name").toString(), QStringLiteral("Test one"));
    const QString secondary = QStringLiteral("# secondary\n0 10 20 30\n1 40 50 60\n");
    QVERIFY(TerrainPaletteFiles::write(files, true, secondary));
    QCOMPARE(TerrainPaletteFiles::read(files, true), secondary);
    QCOMPARE(TerrainPaletteFiles::read(files, false), QString::fromUtf8(valid));
    QVERIFY(put(dir.filePath("hillshade_color_test_one.txt"), "0 1 2 3\n"));
    QVERIFY(TerrainPaletteFiles::catalog(dir, prefixes, false).isEmpty());
    QVERIFY(TerrainPaletteFiles::files(dir, prefixes, QStringLiteral("test_one"), false).isEmpty());
}

void TerrainPaletteFilesTest::selectionRespectsReservedNamesAndDirectoryMembership()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QDir dir(temp.path());
    const QStringList prefixes{QStringLiteral("height_")};
    const QByteArray valid("0, 1 2,3\n1 4 5 6\n");
    QVERIFY(put(dir.filePath("height_default.txt"), valid));
    QVERIFY(put(dir.filePath("height_altitude_default.txt"), valid));
    QVERIFY(dir.mkdir("height_nested"));
    QVERIFY(put(dir.filePath("height_nested/other.txt"), valid));
    QVERIFY(TerrainPaletteFiles::catalog(dir, prefixes, true).isEmpty());
    QVERIFY(TerrainPaletteFiles::files(dir, prefixes, QStringLiteral("default"), false).isEmpty());
    QVERIFY(TerrainPaletteFiles::files(dir, prefixes, QStringLiteral("nested/other"), true).isEmpty());
    const auto key = QStringLiteral("altitude_default");
    QVERIFY(TerrainPaletteFiles::files(dir, prefixes, key, true).isEmpty());
    QCOMPARE(TerrainPaletteFiles::files(dir, prefixes, key, false),
             QStringList{dir.filePath("height_altitude_default.txt")});
}

void TerrainPaletteFilesTest::preservesTextAndRejectsInvalidWrites()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString path = temp.filePath("slope_custom.txt");
    const QStringList paths{path};
    const QString text = QStringLiteral("# metadata\n0%,1,2,3,4,extra\nnv 255 0 1\n");
    QVERIFY(TerrainPaletteFiles::write(paths, false, text));
    QCOMPARE(TerrainPaletteFiles::read(paths, false), text);
    QVERIFY(!TerrainPaletteFiles::write(paths, false, QStringLiteral("nan 1 2 3\n0 1 2 3\n")));
    QVERIFY(!TerrainPaletteFiles::write(paths, false, QStringLiteral("0 1 2 256\n1 2 3 4\n")));
    QVERIFY(!TerrainPaletteFiles::write(paths, true, text));
    QCOMPARE(TerrainPaletteFiles::read(paths, false), text);
    QVERIFY(TerrainPaletteFiles::read(paths, true).isEmpty());
}

void TerrainPaletteFilesTest::enforcesFileSizeLimit()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QDir dir(temp.path());
    const QString path = dir.filePath("slope_large.txt");
    QByteArray bytes = QStringLiteral("# café ").toUtf8();
    const QByteArray rows("\n0 1 2 3\n1 4 5 6\n");
    bytes += QByteArray(1024 * 1024 - bytes.size() - rows.size(), 'x');
    bytes += rows;
    QCOMPARE(bytes.size(), 1024 * 1024);
    const QString text = QString::fromUtf8(bytes);
    QVERIFY(TerrainPaletteFiles::write({path}, false, text));
    QCOMPARE(TerrainPaletteFiles::read({path}, false), text);
    QCOMPARE(TerrainPaletteFiles::catalog(dir, {QStringLiteral("slope_")}, false).size(), 1);

    const QByteArray overLimit = bytes + '\n';
    QVERIFY(!TerrainPaletteFiles::write({path}, false, QString::fromUtf8(overLimit)));
    QCOMPARE(TerrainPaletteFiles::read({path}, false), text);
    QVERIFY(put(path, overLimit));
    QVERIFY(TerrainPaletteFiles::files(dir, {QStringLiteral("slope_")}, QStringLiteral("large"), false).isEmpty());
    QVERIFY(TerrainPaletteFiles::read({path}, false).isEmpty());
    QVERIFY(TerrainPaletteFiles::catalog(dir, {QStringLiteral("slope_")}, false).isEmpty());
}

QTEST_APPLESS_MAIN(TerrainPaletteFilesTest)
#include "TerrainPaletteFilesTest.moc"
