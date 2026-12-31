#include "storage/StorageCopy.h"
#include "CopyEventWatch.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QtTest>
#include <limits>
#include <sys/inotify.h>
#include <unistd.h>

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
    void replacementBetweenFiles_data();
    void replacementBetweenFiles();
    void midFileCancellationCleanup();
private:
    // Superseded inconclusive mid-file oracle; retained only until replaced.
    void replacementAfterProgress_data();
    void replacementAfterProgress();
};

static void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), qint64(contents.size()));
}

static QMap<QString, QByteArray> copyTree(const QString &root);

void StorageCopyTest::midFileCancellationCleanup()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir d(root.path());
    QVERIFY(d.mkdir("from"));
    QVERIFY(d.mkdir("to"));
    const QByteArray payload(2 * 1024 * 1024 + 1, 'x');
    writeFile(root.filePath("from/source"), payload);
    CopyEventWatch watch;
    const int wd = watch.add(root.filePath("to"));
    QVERIFY(wd >= 0);
    bool probeOk = false;
    {
        QFile probe(root.filePath("to/probe"));
        QVERIFY(probe.open(QIODevice::WriteOnly));
        QCOMPARE(probe.write("x"), qint64(1));
        probe.close();
        QVERIFY(probe.remove());
        QVector<CopyEventWatch::Event> events;
        QString error;
        QVERIFY2(watch.drain(events, error), qPrintable(error));
        quint32 masks = 0;
        for (const auto &event : events)
            if (event.watch == wd && event.name == "probe" && event.cookie == 0)
                masks |= event.mask;
        probeOk = (masks & (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE))
            == (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE);
    }
    QVERIFY(probeOk);
    QByteArray temporary;
    bool setupOk = false;
    const auto result = StorageCopy::copy(root.filePath("from"), root.filePath("to"),
        [&](qint64 copied, qint64, const QString &) {
            if (!copied)
                return true;
            const auto names = QDir(root.filePath("to")).entryList(
                {".osmlin-copy-*"}, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
            if (names.size() != 1)
                return false;
            temporary = QFile::encodeName(names.first());
            QVector<CopyEventWatch::Event> prior;
            QString error;
            setupOk = watch.drain(prior, error);
            return false;
        });
    QVector<CopyEventWatch::Event> events;
    QString error;
    const bool drained = watch.drain(events, error);
    QVERIFY(setupOk);
    QVERIFY(result.cancelled);
    QVERIFY(!result.success);
    QVERIFY2(drained, qPrintable(error));
    bool closed = false, removed = false;
    for (const auto &event : events) {
        QCOMPARE(event.watch, wd);
        QCOMPARE(event.name, temporary);
        QCOMPARE(event.cookie, quint32(0));
        QVERIFY(!(event.mask & (IN_CREATE | IN_MOVED_FROM | IN_MOVED_TO)));
        closed |= event.mask & IN_CLOSE_WRITE;
        removed |= event.mask & IN_DELETE;
    }
    QVERIFY(closed);
    QVERIFY(removed);
    QVERIFY(copyTree(root.filePath("to")).isEmpty());
    QFile source(root.filePath("from/source"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.readAll(), payload);
}

static QMap<QString, QByteArray> copyTree(const QString &root)
{
    QMap<QString, QByteArray> tree;
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto path = entries.next();
        const auto relative = QDir(root).relativeFilePath(path);
        const auto info = entries.fileInfo();
        if (info.isDir()) {
            tree.insert(relative, "directory");
        } else {
            QFile file(path);
            tree.insert(relative, file.open(QIODevice::ReadOnly) ? "file:" + file.readAll() : "unreadable");
        }
    }
    return tree;
}

void StorageCopyTest::replacementBetweenFiles_data()
{
    QTest::addColumn<QString>("swap");
    QTest::addColumn<bool>("empty");
    QTest::addColumn<QString>("observation");
    for (const auto &kind : {"root", "child", "ancestor", "control"}) {
        for (const bool empty : {true, false}) {
            for (const auto &observation : {"status", "events", "contents"}) {
                const auto name = QByteArray(kind) + (empty ? "-empty-" : "-multi-") + observation;
                QTest::newRow(name.constData()) << QString::fromLatin1(kind) << empty
                                               << QString::fromLatin1(observation);
            }
        }
    }
}

void StorageCopyTest::replacementBetweenFiles()
{
    QFETCH(QString, swap);
    QFETCH(bool, empty);
    QFETCH(QString, observation);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir d(root.path());
    QVERIFY(d.mkpath("from/a/deep"));
    QVERIFY(d.mkpath("from/b/deep"));
    QVERIFY(d.mkdir("to"));
    const QByteArray firstBytes = empty ? QByteArray{} : QByteArray(2 * 1024 * 1024 + 1, 'a');
    const QByteArray secondBytes = empty ? QByteArray{} : QByteArray(2 * 1024 * 1024 + 1, 'b');
    writeFile(root.filePath("from/a/deep/one"), firstBytes);
    writeFile(root.filePath("from/b/deep/two"), secondBytes);
    const auto sourceBefore = copyTree(root.filePath("from"));
    CopyEventWatch watch;
    QString detached, original, first, second, probeError;
    QMap<QString, QByteArray> detachedBefore;
    QVector<CopyEventWatch::Event> postEvents;
    bool installed = false, probesValid = false, drainOk = false;
    auto callback = [&] {
        if (installed)
            return true;
        const QStringList files{"a/deep/one", "b/deep/two"};
        for (const auto &candidate : files) {
            if (!QFileInfo::exists(root.filePath("to/" + candidate)))
                continue;
            first = candidate;
            second = candidate == files.first() ? files.last() : files.first();
            if (swap == "control") {
                installed = true;
                return true;
            }
            const auto part = second.section('/', 0, 0);
            original = swap == "root" ? "to" : swap == "ancestor"
                ? "to/" + part : "to/" + part + "/deep";
            detached = original + "-detached";
            if (!d.rename(original, detached) || !d.mkpath(original))
                return false;
            const auto oldParent = root.filePath(swap == "root" ? detached + "/" + part + "/deep"
                : swap == "ancestor" ? detached + "/deep" : detached);
            const auto newParent = root.filePath("to/" + part + "/deep");
            if (!d.mkpath("to/" + part + "/deep"))
                return false;
            writeFile(newParent + "/sentinel", "safe");
            const int oldWatch = watch.add(oldParent);
            const int newWatch = watch.add(newParent);
            if (oldWatch < 0 || newWatch < 0)
                return false;
            for (const auto &path : {oldParent, newParent}) {
                QFile probe(path + "/probe");
                if (!probe.open(QIODevice::WriteOnly) || probe.write("x") != 1)
                    return false;
                probe.close();
                if (!probe.remove())
                    return false;
            }
            QVector<CopyEventWatch::Event> probes;
            if (!watch.drain(probes, probeError))
                return false;
            auto validProbe = [&](int wd) {
                quint32 masks = 0;
                for (const auto &event : probes)
                    if (event.watch == wd && event.name == "probe" && event.cookie == 0)
                        masks |= event.mask;
                return (masks & (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE))
                    == (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE);
            };
            probesValid = validProbe(oldWatch) && validProbe(newWatch);
            detachedBefore = copyTree(root.filePath(detached));
            installed = true;
            return true;
        }
        return true;
    };
    const auto result = StorageCopy::copy(root.filePath("from"), root.filePath("to"), {}, callback);
    if (swap != "control" && installed)
        drainOk = watch.drain(postEvents, probeError);
    QVERIFY2(installed, "between-file replacement did not run");
    if (observation == "status") {
        QCOMPARE(result.success, swap == "control");
        QVERIFY(!result.cancelled);
    } else if (observation == "events") {
        if (swap != "control") {
            QVERIFY2(probesValid, "named positive probes were not observed on both parents");
            QVERIFY2(drainOk, qPrintable(probeError));
            for (const auto &event : postEvents)
                qInfo() << "post-swap" << event.watch << event.name << Qt::hex << event.mask << event.cookie;
            QVERIFY2(postEvents.isEmpty(), "file activity after between-file replacement");
        }
    } else {
        QCOMPARE(copyTree(root.filePath("from")), sourceBefore);
        if (swap != "control") {
            QCOMPARE(copyTree(root.filePath(detached)), detachedBefore);
            const auto parent = root.filePath("to/" + second.section('/', 0, 0) + "/deep");
            QCOMPARE(copyTree(parent), (QMap<QString, QByteArray>{{"sentinel", "file:safe"}}));
        } else {
            QCOMPARE(copyTree(root.filePath("to")), sourceBefore);
        }
        const auto firstPath = swap == "root" ? detached + "/" + first : "to/" + first;
        QFile published(root.filePath(firstPath));
        QVERIFY(published.open(QIODevice::ReadOnly));
        QCOMPARE(published.readAll(), first == "a/deep/one" ? firstBytes : secondBytes);
    }
}

void StorageCopyTest::replacementAfterProgress_data()
{
    QTest::addColumn<bool>("rootSwap");
    QTest::addColumn<bool>("checkEvents");
    QTest::newRow("root-transient") << true << true;
    QTest::newRow("root-final") << true << false;
    QTest::newRow("child-transient") << false << true;
    QTest::newRow("child-final") << false << false;
}

void StorageCopyTest::replacementAfterProgress()
{
    QFETCH(bool, rootSwap);
    QFETCH(bool, checkEvents);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir dir(root.path());
    QVERIFY(dir.mkpath("from/nested"));
    QVERIFY(dir.mkdir("to"));
    const QByteArray payload(1024 * 1024 + 8, 'x');
    writeFile(root.filePath("from/nested/map"), payload);
    bool swapped = false;
    bool watched = false;
    bool watcherValidated = false;
    const int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    QVERIFY(fd >= 0);
    int watch = -1;
    const auto result = StorageCopy::copy(root.filePath("from"), root.filePath("to"),
        [&](qint64 copied, qint64, const QString &) {
            if (copied && !swapped) {
                const QString old = rootSwap ? "to" : "to/nested";
                const QString detached = rootSwap ? "detached" : "to/detached";
                swapped = dir.rename(old, detached) && dir.mkdir(old);
                if (swapped) {
                    QFile sentinel(root.filePath(old + "/sentinel"));
                    swapped = sentinel.open(QIODevice::WriteOnly) && sentinel.write("safe") == 4;
                    sentinel.close();
                    const QString watchedPath = root.filePath(detached + (rootSwap ? "/nested" : ""));
                    watch = inotify_add_watch(fd, QFile::encodeName(watchedPath).constData(),
                                              IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE | IN_MOVED_TO);
                    watched = watch >= 0;
                    if (watched) {
                        QFile probe(watchedPath + "/watcher-probe");
                        const bool wrote = probe.open(QIODevice::WriteOnly) && probe.write("p") == 1;
                        probe.close();
                        const bool removed = probe.remove();
                        char initial[8192];
                        const auto n = ::read(fd, initial, sizeof(initial));
                        watcherValidated = wrote && removed && n > 0;
                    }
                }
            }
            return true;
        });
    QByteArray events;
    char buffer[8192];
    for (ssize_t n; (n = ::read(fd, buffer, sizeof(buffer))) > 0;)
        events.append(buffer, int(n));
    ::close(fd);
    QVERIFY(swapped);
    QVERIFY(watched);
    QVERIFY(watcherValidated);
    QVERIFY(!result.success);
    const auto readBytes = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    if (checkEvents) {
        QVERIFY2(events.isEmpty(), "Detached destination received filesystem activity after replacement");
    } else {
        QCOMPARE(readBytes(root.filePath("from/nested/map")), payload);
        QCOMPARE(readBytes(root.filePath(rootSwap ? "to/sentinel" : "to/nested/sentinel")), QByteArray("safe"));
        const QString detached = root.filePath(rootSwap ? "detached/nested" : "to/detached");
        QCOMPARE(QDir(detached).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 0);
        QVERIFY(!QFile::exists(root.filePath(rootSwap ? "to/nested/map" : "to/nested/map")));
    }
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
