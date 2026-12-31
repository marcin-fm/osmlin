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
    void replacementAtBoundaries_data();
    void replacementAtBoundaries();
    void manySiblingDirectoriesAndFinalSwap();

};

static void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), qint64(contents.size()));
}

static QMap<QString, QByteArray> copyTree(const QString &root);

void StorageCopyTest::manySiblingDirectoriesAndFinalSwap()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir d(root.path());
    QVERIFY(d.mkdir("from"));
    QVERIFY(d.mkdir("to"));
    for (int i = 0; i < 512; ++i)
        QVERIFY(d.mkdir(QStringLiteral("from/d%1").arg(i, 3, 10, QLatin1Char('0'))));
    bool swapped = false;
    const auto result = StorageCopy::copy(root.filePath("from"), root.filePath("to"), {},
        [&] {
            if (!swapped && QDir(root.filePath("to")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 512) {
                if (!d.rename("to/d000", "to/detached") || !d.mkdir("to/d000"))
                    return false;
                swapped = true;
            }
            return true;
        });
    QVERIFY(swapped);
    QVERIFY(!result.success);
    QVERIFY(!result.cancelled);
    QVERIFY(result.error.contains(QStringLiteral("Destination directory changed")));
    QVERIFY(QDir(root.filePath("to/detached")).isEmpty());
    QVERIFY(QDir(root.filePath("to/d000")).isEmpty());
}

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
    const QFileInfo rootInfo(root);
    if (rootInfo.isSymLink()) {
        tree.insert(QStringLiteral("."), "symlink:" + QFile::encodeName(rootInfo.symLinkTarget()));
        return tree;
    }
    if (!rootInfo.exists() || !rootInfo.isDir()) {
        tree.insert(QStringLiteral("."), "missing-or-not-directory");
        return tree;
    }
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto path = entries.next();
        const auto relative = QDir(root).relativeFilePath(path);
        const auto info = entries.fileInfo();
        if (info.isSymLink()) {
            tree.insert(relative, "symlink:" + QFile::encodeName(info.symLinkTarget()));
        } else if (info.isDir()) {
            tree.insert(relative, "directory");
        } else {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                tree.insert(relative, "unreadable");
            } else {
                const auto contents = file.readAll();
                tree.insert(relative, file.error() == QFileDevice::NoError && file.atEnd()
                    ? "file:" + contents : QByteArray("read-error"));
            }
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
    bool installed = false, probesValid = false, drainOk = false, secondUnopened = false;
    auto callback = [&] {
        if (installed)
            return true;
        const QStringList files{"a/deep/one", "b/deep/two"};
        for (const auto &candidate : files) {
            if (!QFileInfo::exists(root.filePath("to/" + candidate)))
                continue;
            first = candidate;
            second = candidate == files.first() ? files.last() : files.first();
            const auto secondParent = root.filePath("to/" + second.section('/', 0, 0) + "/deep");
            secondUnopened = !QFileInfo::exists(root.filePath("to/" + second))
                && QDir(secondParent).entryList({QStringLiteral(".osmlin-copy-*")},
                       QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty();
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
    QVERIFY2(secondUnopened, "second file was already open or published at the swap boundary");
    if (observation == "status") {
        QStringList differences;
        if (result.success != (swap == "control"))
            differences.append(QStringLiteral("unexpected success status"));
        if (result.cancelled)
            differences.append(QStringLiteral("unexpected cancellation"));
        QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QStringLiteral("; "))));
    } else if (observation == "events") {
        if (swap != "control") {
            QVERIFY2(probesValid, "named positive probes were not observed on both parents");
            QVERIFY2(drainOk, qPrintable(probeError));
            for (const auto &event : postEvents)
                qInfo() << "post-swap" << event.watch << event.name << Qt::hex << event.mask << event.cookie;
            QVERIFY2(postEvents.isEmpty(), "file activity after between-file replacement");
        }
    } else {
        QStringList differences;
        const auto checkTree = [&](const QString &label, const QMap<QString, QByteArray> &actual,
                                   const QMap<QString, QByteArray> &expected) {
            if (actual != expected)
                differences.append(label + QStringLiteral(": contents differ"));
        };
        checkTree(QStringLiteral("source"), copyTree(root.filePath("from")), sourceBefore);
        if (swap != "control") {
            checkTree(QStringLiteral("detached"), copyTree(root.filePath(detached)), detachedBefore);
            const auto parent = root.filePath("to/" + second.section('/', 0, 0) + "/deep");
            checkTree(QStringLiteral("replacement parent"), copyTree(parent),
                      QMap<QString, QByteArray>{{"sentinel", "file:safe"}});
        } else {
            checkTree(QStringLiteral("control destination"), copyTree(root.filePath("to")), sourceBefore);
        }
        const auto firstPath = swap == "root" ? detached + "/" + first : "to/" + first;
        QFile published(root.filePath(firstPath));
        if (!published.open(QIODevice::ReadOnly))
            differences.append(QStringLiteral("first published file: cannot read"));
        else if (published.readAll() != (first == "a/deep/one" ? firstBytes : secondBytes))
            differences.append(QStringLiteral("first published file: bytes differ"));
        QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QStringLiteral("; "))));
    }
}

void StorageCopyTest::replacementAtBoundaries_data()
{
    QTest::addColumn<QString>("phase");
    QTest::addColumn<bool>("empty");
    QTest::addColumn<QString>("observation");
    for (const auto &phase : {"pre-mkdir", "late-child", "late-directory", "nested-mkdir", "empty-open"}) {
        for (const bool empty : {false, true}) {
            if ((QByteArray(phase) == "late-directory" && empty)
                || (QByteArray(phase) == "empty-open" && !empty)
                || (QByteArray(phase) == "nested-mkdir" && empty))
                continue;
            for (const auto &observation : {"status", "events", "contents"}) {
                const auto row = QByteArray(phase) + (empty ? "-empty-" : "-bytes-") + observation;
                QTest::newRow(row.constData()) << QString::fromLatin1(phase) << empty
                                               << QString::fromLatin1(observation);
            }
        }
    }
}

void StorageCopyTest::replacementAtBoundaries()
{
    QFETCH(QString, phase);
    QFETCH(bool, empty);
    QFETCH(QString, observation);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir d(root.path());
    QVERIFY(d.mkpath("from/nested"));
    if (phase == "nested-mkdir")
        QVERIFY(d.mkpath("from/nested/child"));
    QVERIFY(d.mkdir("to"));
    const QByteArray payload = empty ? QByteArray{} : QByteArray("synthetic-content");
    if (phase != "late-directory" && phase != "nested-mkdir") {
        writeFile(root.filePath("from/nested/one"), payload);
        if (phase != "empty-open")
            writeFile(root.filePath("from/nested/two"), payload);
    }
    const auto sourceBefore = copyTree(root.filePath("from"));
    CopyEventWatch watch;
    QVector<CopyEventWatch::Event> events;
    QString error;
    QMap<QString, QByteArray> detachedBefore, replacementBefore;
    bool swapped = false, probesValid = false;
    int detachedWatch = -1;
    QByteArray openTemporary;
    auto replace = [&]() {
        const QString original = phase == "pre-mkdir" ? "to" : "to/nested";
        const QString detached = phase == "pre-mkdir" ? "detached" : "to/detached";
        if (!d.rename(original, detached) || !d.mkdir(original))
            return false;
        const auto oldPath = root.filePath(detached);
        const auto newPath = root.filePath(original);
        if (phase == "empty-open") {
            const auto names = QDir(oldPath).entryList({QStringLiteral(".osmlin-copy-*")}, QDir::Files | QDir::Hidden);
            if (names.size() != 1)
                return false;
            openTemporary = QFile::encodeName(names.first());
        }
        writeFile(newPath + "/sentinel", "safe");
        const int oldWatch = watch.add(oldPath);
        const int newWatch = watch.add(newPath);
        detachedWatch = oldWatch;
        if (oldWatch < 0 || newWatch < 0)
            return false;
        for (const auto &path : {oldPath, newPath}) {
            QFile probe(path + "/probe");
            if (!probe.open(QIODevice::WriteOnly) || probe.write("x") != 1)
                return false;
            probe.close();
            if (!probe.remove())
                return false;
        }
        QVector<CopyEventWatch::Event> probes;
        if (!watch.drain(probes, error))
            return false;
        auto valid = [&](int id) {
            quint32 mask = 0;
            for (const auto &event : probes)
                if (event.watch == id && event.name == "probe" && event.cookie == 0)
                    mask |= event.mask;
            return (mask & (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE))
                == (IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE);
        };
        probesValid = valid(oldWatch) && valid(newWatch);
        detachedBefore = copyTree(oldPath);
        replacementBefore = copyTree(newPath);
        swapped = true;
        return true;
    };
    const auto result = StorageCopy::copy(root.filePath("from"), root.filePath("to"),
        [&](qint64 copied, qint64, const QString &) {
            return phase != "pre-mkdir" || copied != 0 || swapped || replace();
        },
        [&] {
            if (phase == "pre-mkdir" || swapped)
                return true;
            const auto directory = root.filePath("to/nested");
            const auto temp = QDir(directory).entryList({QStringLiteral(".osmlin-copy-*")}, QDir::Files | QDir::Hidden);
            const bool ready = phase == "late-directory" || phase == "nested-mkdir"
                ? QFileInfo(directory).isDir() : phase == "empty-open"
                ? temp.size() == 1 && !QFileInfo::exists(directory + "/one")
                : QFileInfo::exists(directory + "/one") && QFileInfo::exists(directory + "/two");
            return !ready || replace();
        });
    const bool drained = swapped && watch.drain(events, error);
    QVERIFY2(swapped, "requested boundary was not reached");
    if (observation == "status") {
        const QStringList errors{result.success ? QStringLiteral("unexpected success") : QString(),
                                 result.cancelled ? QStringLiteral("unexpected cancellation") : QString()};
        QVERIFY2(!result.success && !result.cancelled, qPrintable(errors.join("; ")));
    } else if (observation == "events") {
        QVERIFY2(probesValid, "positive watcher probes failed");
        QVERIFY2(drained, qPrintable(error));
        for (const auto &event : events)
            qInfo() << "post-swap" << event.watch << event.name << Qt::hex << event.mask << event.cookie;
        if (phase == "empty-open") {
            QCOMPARE(events.size(), 2);
            QCOMPARE(events[0].watch, detachedWatch);
            QCOMPARE(events[0].name, openTemporary);
            QCOMPARE(events[0].mask, quint32(IN_CLOSE_WRITE));
            QCOMPARE(events[0].cookie, quint32(0));
            QCOMPARE(events[1].watch, detachedWatch);
            QCOMPARE(events[1].name, openTemporary);
            QCOMPARE(events[1].mask, quint32(IN_DELETE));
            QCOMPARE(events[1].cookie, quint32(0));
        } else {
            QVERIFY2(events.isEmpty(), "unexpected filesystem activity after replacement");
        }
    } else {
        QStringList differences;
        if (copyTree(root.filePath("from")) != sourceBefore)
            differences << "source changed";
        if (phase == "empty-open") {
            for (auto it = detachedBefore.begin(); it != detachedBefore.end();) {
                if (it.key() == QString::fromLocal8Bit(openTemporary))
                    it = detachedBefore.erase(it);
                else
                    ++it;
            }
        }
        if (copyTree(root.filePath(phase == "pre-mkdir" ? "detached" : "to/detached")) != detachedBefore)
            differences << "detached tree changed";
        if (copyTree(root.filePath(phase == "pre-mkdir" ? "to" : "to/nested")) != replacementBefore)
            differences << "replacement tree changed";
        if (phase == "late-child") {
            for (const auto &name : {"one", "two"}) {
                QFile file(root.filePath(QStringLiteral("to/detached/") + name));
                if (!file.open(QIODevice::ReadOnly) || file.readAll() != payload || file.error() != QFileDevice::NoError)
                    differences << QStringLiteral("published %1 changed").arg(name);
            }
        }
        QVERIFY2(differences.isEmpty(), qPrintable(differences.join("; ")));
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
