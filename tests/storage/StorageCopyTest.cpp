#include "storage/StorageCopy.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QtTest>
#include <limits>

class StorageCopyTest : public QObject {
    Q_OBJECT
private slots:
    void copiesWithoutRemovingOriginal();
    void rejectsConflictAndOverlap();
    void rejectsLateDestinationConflict();
    void rejectsLateDirectoryConflict();
    void rejectsDestinationParentSymlinkBeforeCopy();
    void rejectsDestinationParentSwapDuringCopy();
    void rejectsMovedDestinationRoot();
    void rejectsMovedSourceRoot();
    void rejectsLateSourceRootEntry();
    void rejectsLateNestedSourceEntry();
    void rejectsAlreadyCopiedSourceChange();
    void cancellationRetainsOriginal();
    void rejectsSymlinks();
    void rejectsLateSourceSymlink();
    void rejectsLateSourceParentSymlink();
    void rejectsSourceModifiedDuringCopy();
    void rejectsSourceReplacedAfterPreflight();
    void rejectsInsufficientSpace();
    void cancelsDuringPreflight();
    void cancelsDuringCopyWithoutProgress();
    void cancelsEmptyCopyAfterPreflight();
};

static void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), qint64(contents.size()));
}

void StorageCopyTest::rejectsAlreadyCopiedSourceChange()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const QString source = root.path() + "/from/map";
    writeFile(source, "original");
    bool changed = false;
    bool continued = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied)
                continued = true;
            return true;
        }, [&] {
            if (continued && !changed && QFile::exists(root.path() + "/to/map")) {
                QFile file(source);
                changed = file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                    && file.write("modified") == 8 && file.flush();
            }
            return true;
        });
    QVERIFY(changed);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(source));
    QCOMPARE(result.error, QStringLiteral("Source file changed: map"));
}

void StorageCopyTest::rejectsLateNestedSourceEntry()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    writeFile(root.path() + "/from/maps/map", "contents");
    bool added = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (!copied && !added) {
                QFile late(root.path() + "/from/maps/late");
                added = late.open(QIODevice::WriteOnly) && late.write("late") == 4 && late.flush();
            }
            return true;
        });
    QVERIFY(added);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(root.path() + "/from/maps/map"));
    QVERIFY(QFile::exists(root.path() + "/from/maps/late"));
    QCOMPARE(result.error, QStringLiteral("Source directory changed: maps"));
}

void StorageCopyTest::rejectsLateSourceRootEntry()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", "contents");
    bool added = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (!copied && !added) {
                QFile late(root.path() + "/from/late");
                added = late.open(QIODevice::WriteOnly) && late.write("late") == 4 && late.flush();
            }
            return true;
        });
    QVERIFY(added);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(root.path() + "/from/map"));
    QVERIFY(QFile::exists(root.path() + "/from/late"));
    QCOMPARE(result.error, QStringLiteral("Source directory changed during copy."));
}

void StorageCopyTest::rejectsMovedSourceRoot()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", "contents");
    bool moved = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (!copied && !moved)
                moved = QDir(root.path()).rename("from", "original")
                    && QDir(root.path()).mkdir("from");
            return true;
        });
    QVERIFY(moved);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(root.path() + "/original/map"));
    QCOMPARE(result.error, QStringLiteral("Source directory changed during copy."));
}

void StorageCopyTest::rejectsSourceModifiedDuringCopy()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const auto source = root.path() + "/from/map";
    writeFile(source, QByteArray(2 * 1024 * 1024, 'a'));
    bool modified = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied && !modified) {
                QFile file(source);
                modified = file.open(QIODevice::WriteOnly)
                    && file.write(QByteArray(2 * 1024 * 1024, 'b')) == 2 * 1024 * 1024
                    && file.flush();
            }
            return true;
        });
    QVERIFY(modified);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(source));
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
    QVERIFY(QDir(root.path() + "/to").entryList(QDir::Files | QDir::Hidden).isEmpty());
}

void StorageCopyTest::rejectsSourceReplacedAfterPreflight()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const auto source = root.path() + "/from/map";
    writeFile(source, "original");
    writeFile(root.path() + "/replacement", "replaced");
    bool replaced = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (!copied && !replaced)
                replaced = QFile::rename(source, root.path() + "/original")
                    && QFile::rename(root.path() + "/replacement", source);
            return true;
        });
    QVERIFY(replaced);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(QFile::exists(root.path() + "/original"));
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
    QVERIFY(QDir(root.path() + "/to").entryList(QDir::Files | QDir::Hidden).isEmpty());
}

void StorageCopyTest::copiesWithoutRemovingOriginal()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    writeFile(root.path() + "/from/maps/map.obf", "map contents");
    qint64 last = -1;
    bool monotonic = true;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64 total, const QString &) {
            monotonic = monotonic && copied >= last;
            last = copied;
            return total == 12;
        });
    QVERIFY2(result.success, qPrintable(result.error));
    QVERIFY(monotonic);
    QCOMPARE(last, 12);
    QVERIFY(QFile::exists(root.path() + "/from/maps/map.obf"));
    QFile file(root.path() + "/to/maps/map.obf");
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("map contents"));
}

void StorageCopyTest::rejectsConflictAndOverlap()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", "source");
    writeFile(root.path() + "/to/map", "destination");
    QVERIFY(!StorageCopy::copy(root.path() + "/from", root.path() + "/to").success);
    QVERIFY(!StorageCopy::copy(root.path() + "/from", root.path()).success);
    const auto rootResult = StorageCopy::copy(QStringLiteral("/"), root.path() + "/to");
    QVERIFY(!rootResult.success);
    QVERIFY(rootResult.error.contains(QStringLiteral("overlap")));
    QFile target(root.path() + "/to/map");
    QVERIFY(target.open(QIODevice::ReadOnly));
    QCOMPARE(target.readAll(), QByteArray("destination"));
}

void StorageCopyTest::cancellationRetainsOriginal()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", QByteArray(2 * 1024 * 1024, 'x'));
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [](qint64 copied, qint64, const QString &) { return copied == 0; });
    QVERIFY(result.cancelled);
    QVERIFY(!result.success);
    QCOMPARE(QFileInfo(root.path() + "/from/map").size(), 2 * 1024 * 1024);
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
}

void StorageCopyTest::rejectsLateDestinationConflict()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const QString source = root.path() + "/from/map";
    const QString target = root.path() + "/to/map";
    writeFile(source, "source");
    bool created = false;
    bool writeSucceeded = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied && !created) {
                created = true;
                QFile file(target);
                writeSucceeded = file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                    && file.write("other") == 5 && file.flush();
            }
            return true;
        });
    QVERIFY(created);
    QVERIFY(writeSucceeded);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(result.error.contains(QStringLiteral("Destination already contains")));
    QFile destination(target);
    QVERIFY(destination.open(QIODevice::ReadOnly));
    QCOMPARE(destination.readAll(), QByteArray("other"));
    QFile original(source);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("source"));
    QCOMPARE(QDir(root.path() + "/to").entryList(QDir::Files | QDir::Hidden), QStringList({"map"}));
}

void StorageCopyTest::rejectsLateDirectoryConflict()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    writeFile(root.path() + "/from/maps/map", "source");
    bool created = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied == 0)
                created = QDir(root.path() + "/to").mkdir("maps");
            return true;
        });
    QVERIFY(created);
    QVERIFY(!result.success);
    QVERIFY(QFile::exists(root.path() + "/from/maps/map"));
    QVERIFY(QDir(root.path() + "/to/maps").exists());
    QVERIFY(!QFile::exists(root.path() + "/to/maps/map"));
}

void StorageCopyTest::rejectsSymlinks()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/original", "data");
    QVERIFY(QFile::link(root.path() + "/original", root.path() + "/from/link"));
    QVERIFY(!StorageCopy::copy(root.path() + "/from", root.path() + "/to").success);
}

void StorageCopyTest::rejectsDestinationParentSymlinkBeforeCopy()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path()).mkdir("outside"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    QVERIFY(QDir(root.path() + "/from/maps").mkdir("nested"));
    writeFile(root.path() + "/from/maps/nested/map", "source");
    bool replaced = false;
    int calls = 0;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        {}, [&] {
            ++calls;
            if (QDir(root.path() + "/to/maps").exists() && !replaced)
                replaced = QDir(root.path() + "/to").rename("maps", "old")
                    && QFile::link(root.path() + "/outside", root.path() + "/to/maps");
            return true;
        });
    Q_UNUSED(calls);
    QVERIFY(replaced);
    QVERIFY(!result.success);
    QVERIFY(!QFile::exists(root.path() + "/outside/nested"));
    QVERIFY(QFile::exists(root.path() + "/from/maps/nested/map"));
}

void StorageCopyTest::rejectsDestinationParentSwapDuringCopy()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path()).mkdir("outside"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    writeFile(root.path() + "/from/maps/map", "source");
    bool replaced = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied && !replaced)
                replaced = QDir(root.path() + "/to").rename("maps", "old")
                    && QFile::link(root.path() + "/outside", root.path() + "/to/maps");
            return true;
        });
    QVERIFY(replaced);
    QVERIFY(!result.success);
    QVERIFY(!QFile::exists(root.path() + "/outside/map"));
    QCOMPARE(QDir(root.path() + "/outside").entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 0);
    QCOMPARE(QDir(root.path() + "/to/old").entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 0);
    QVERIFY(QFile::exists(root.path() + "/from/maps/map"));
}

void StorageCopyTest::rejectsMovedDestinationRoot()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", "source");
    bool moved = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64 copied, qint64, const QString &) {
            if (copied && !moved)
                moved = QDir(root.path()).rename("to", "old")
                    && QDir(root.path()).mkdir("to");
            return true;
        });
    QVERIFY(moved);
    QVERIFY(!result.success);
    QVERIFY(result.error.contains("Destination directory changed"));
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
    QVERIFY(QFile::exists(root.path() + "/from/map"));
}

void StorageCopyTest::rejectsLateSourceSymlink()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const QString source = root.path() + "/from/map";
    const QString outside = root.path() + "/outside";
    writeFile(source, "source");
    writeFile(outside, "secret");
    bool replaced = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64, qint64, const QString &) {
            replaced = QFile::remove(source) && QFile::link(outside, source);
            return true;
        });
    QVERIFY(replaced);
    QVERIFY(!result.success);
    QVERIFY(QFileInfo(source).isSymLink());
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
    QFile original(outside);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("secret"));
}

void StorageCopyTest::rejectsLateSourceParentSymlink()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    QVERIFY(QDir(root.path()).mkdir("outside"));
    QVERIFY(QDir(root.path() + "/from").mkdir("maps"));
    writeFile(root.path() + "/from/maps/map", "source");
    writeFile(root.path() + "/outside/map", "secret");
    bool replaced = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64, qint64, const QString &) {
            replaced = QDir(root.path() + "/from").rename("maps", "original")
                && QFile::link(root.path() + "/outside", root.path() + "/from/maps");
            return true;
        });
    QVERIFY(replaced);
    QVERIFY(!result.success);
    QVERIFY(!QFile::exists(root.path() + "/to/maps/map"));
    QFile original(root.path() + "/from/original/map");
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("source"));
}

void StorageCopyTest::rejectsInsufficientSpace()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const qint64 available = QStorageInfo(root.path() + "/to").bytesAvailable();
    constexpr qint64 margin = qint64(4) * 1024 * 1024 * 1024;
    if (available < 0 || available > std::numeric_limits<qint64>::max() - margin)
        QSKIP("Available space is not measurable.");
    QFile sparse(root.path() + "/from/large");
    QVERIFY(sparse.open(QIODevice::WriteOnly));
    if (!sparse.resize(available + margin))
        QSKIP("Filesystem does not support a sparse test file of the required size.");
    sparse.close();
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to");
    QVERIFY(!result.success);
    QVERIFY(result.error.contains("insufficient space"));
    QVERIFY(QFile::exists(sparse.fileName()));
    QVERIFY(!QFile::exists(root.path() + "/to/large"));
}

void StorageCopyTest::cancelsDuringPreflight()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    writeFile(root.path() + "/from/map", "source");
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
                                         {}, [] { return false; });
    QVERIFY(result.cancelled);
    QVERIFY(QFile::exists(root.path() + "/from/map"));
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
}

void StorageCopyTest::cancelsDuringCopyWithoutProgress()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    const auto source = root.path() + "/from/map";
    writeFile(source, QByteArray(3 * 1024 * 1024, 'x'));
    int checks = 0;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
                                         {}, [&] { return ++checks < 4; });
    QVERIFY(result.cancelled);
    QVERIFY(!result.success);
    QCOMPARE(QFileInfo(source).size(), 3 * 1024 * 1024);
    QVERIFY(!QFile::exists(root.path() + "/to/map"));
}

void StorageCopyTest::cancelsEmptyCopyAfterPreflight()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("from"));
    QVERIFY(QDir(root.path()).mkdir("to"));
    bool cancelled = false;
    const auto result = StorageCopy::copy(root.path() + "/from", root.path() + "/to",
        [&](qint64, qint64, const QString &) {
            cancelled = true;
            return true;
        }, [&] { return !cancelled; });
    QVERIFY(result.cancelled);
    QVERIFY(!result.success);
    QVERIFY(QDir(root.path() + "/from").exists());
}

QTEST_GUILESS_MAIN(StorageCopyTest)
#include "StorageCopyTest.moc"
