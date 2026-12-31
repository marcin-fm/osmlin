#include "storage/StorageLocation.h"
#include "settings/SetupInventory.h"
#include "StorageLocationTest.h"
#include "StorageTestFiles.h"
#include "settings/LegacyStorageInspection.h"
#include "settings/StorageRecoveryCandidate.h"
#include "settings/StorageRecoveryReview.h"

#include <QDir>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

void StorageLocationTest::recoveryReviewInvalidatesConsent()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir directory(root.path());
    QVERIFY(directory.mkdir(QStringLiteral("data")));
    QVERIFY(directory.mkdir(QStringLiteral("media")));
    const auto data = inspectRecoverySelection(root.filePath(QStringLiteral("data")));
    const auto media = inspectRecoverySelection(root.filePath(QStringLiteral("media")));
    QVERIFY(data.candidate.error.isEmpty());
    QVERIFY(media.candidate.error.isEmpty());
    StorageRecoveryReview review;
    using Location = StorageRecoveryReview::Location;
    review.select(Location::Data, data);
    review.select(Location::Media, media);
    QVERIFY(review.confirm(Location::Data, data));
    QVERIFY(review.confirm(Location::Media, media));
    QVERIFY(review.review(data, media));
    review.select(Location::Media, media);
    QVERIFY(!review.reviewed());
    QVERIFY(review.confirm(Location::Media, media));
    QVERIFY(!review.review(data, media));
    QVERIFY(review.confirm(Location::Data, data));
    QVERIFY(review.confirm(Location::Media, media));
    QVERIFY(!review.review(data, data));
    QVERIFY(review.confirm(Location::Data, data));
    QVERIFY(review.confirm(Location::Media, media));
    QVERIFY(review.review(data, media));
    review.cancel();
    QVERIFY(!review.reviewed());
    QVERIFY(!review.confirm(Location::Data, data));
}

void StorageLocationTest::recoverySelectionDetectsReplacement()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir directory(root.path());
    QVERIFY(directory.mkdir(QStringLiteral("data")));
    QVERIFY(directory.mkdir(QStringLiteral("media")));
    const auto data = root.filePath(QStringLiteral("data"));
    const auto media = root.filePath(QStringLiteral("media"));
    const auto confirmed = inspectRecoverySelection(data);
    QVERIFY(confirmed.candidate.error.isEmpty());
    bool identityAttempted = false;
    const auto failedAfterInspection = inspectRecoverySelectionWith(data, [&](const char *, struct stat *) {
        identityAttempted = true;
        return -1;
    });
    QVERIFY(identityAttempted);
    QVERIFY(!failedAfterInspection.candidate.error.isEmpty());
    QVERIFY(!recoverySelectionUnchanged(confirmed, failedAfterInspection));
    const auto missing = inspectRecoverySelection(root.filePath(QStringLiteral("missing")));
    QVERIFY(!missing.candidate.error.isEmpty());
    QVERIFY(!recoverySelectionUnchanged(confirmed, missing));
    QVERIFY(recoverySelectionUnchanged(confirmed, inspectRecoverySelection(data)));
    QVERIFY(!recoverySelectionUnchanged(confirmed, inspectRecoverySelection(media)));
    QVERIFY(recoveryPathsOverlap(data, data + QStringLiteral("/nested")));
    QVERIFY(recoveryPathsOverlap(QStringLiteral("/"), data));
    QVERIFY(recoveryPathsOverlap(QString(), data));
    QVERIFY(recoveryPathsOverlap(QStringLiteral("relative"), data));
    QVERIFY(recoveryPathsOverlap(data + QStringLiteral("/../media"), media));
    QVERIFY(!recoveryPathsOverlap(data, media));
    QVERIFY(directory.rename(QStringLiteral("data"), QStringLiteral("previous")));
    QVERIFY(directory.mkdir(QStringLiteral("data")));
    QVERIFY(!recoverySelectionUnchanged(confirmed, inspectRecoverySelection(data)));
}

void StorageLocationTest::recoveryCandidateInspectionIsReadOnly()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto before = QDir(root.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    const auto candidate = inspectStorageRecoveryCandidate(root.path());
    QVERIFY2(candidate.error.isEmpty(), qPrintable(candidate.error));
    QCOMPARE(candidate.path, QFileInfo(root.path()).canonicalFilePath());
    QVERIFY(!candidate.device.isEmpty());
    QVERIFY(!inspectStorageRecoveryCandidate(QStringLiteral("relative")).error.isEmpty());
    QVERIFY(!inspectStorageRecoveryCandidate(root.filePath(QStringLiteral("missing"))).error.isEmpty());
    QVERIFY(!inspectStorageRecoveryCandidate(QStringLiteral("/")).error.isEmpty());
    QCOMPARE(QDir(root.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), before);
    const auto link = root.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(root.path(), link));
    QVERIFY(!inspectStorageRecoveryCandidate(link).error.isEmpty());
    QVERIFY(!inspectStorageRecoveryCandidate(link + QStringLiteral("/../")).error.isEmpty());
    QVERIFY(!inspectStorageRecoveryCandidate(link + QStringLiteral("/../candidate")).error.isEmpty());
    QVERIFY(QDir(root.path()).mkdir(QStringLiteral("candidate")));
    QVERIFY(!inspectStorageRecoveryCandidate(link + QStringLiteral("/candidate")).error.isEmpty());
}

void StorageLocationTest::legacyStorageInspectionIsReadOnly()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = root.filePath(QStringLiteral("legacy.conf"));
    QVERIFY(QDir(root.path()).mkdir(QStringLiteral("data")));
    QVERIFY(QDir(root.filePath(QStringLiteral("data"))).mkdir(QStringLiteral("nested")));
    const auto sentinelPath = root.filePath(QStringLiteral("data/nested/sentinel"));
    {
        QFile sentinel(sentinelPath);
        QVERIFY(sentinel.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(sentinel.write("keep"), qint64(4));
    }
    const auto entries = [&] {
        return QDir(root.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
    };
    const auto beforeAbsent = entries();
    QVERIFY(legacyStorageProblem(path).isEmpty());
    QVERIFY(!QFileInfo::exists(path));
    QCOMPARE(entries(), beforeAbsent);
    {
        QFile empty(path);
        QVERIFY(empty.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    }
    const auto beforeEmpty = entries();
    QVERIFY(legacyStorageProblem(path).isEmpty());
    QCOMPARE(entries(), beforeEmpty);
    QCOMPARE(QFileInfo(path).size(), qint64(0));
    QVERIFY(QFile::remove(path));
    {
        QSettings old(path, QSettings::IniFormat);
        old.setValue(QStringLiteral("storage/data"), QStringLiteral("/missing"));
        old.sync();
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto original = file.readAll();
    file.close();
    const auto beforeInvalid = entries();
    QVERIFY(!legacyStorageProblem(path).isEmpty());
    QCOMPARE(entries(), beforeInvalid);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
    file.close();
    {
        QSettings old(path, QSettings::IniFormat);
        old.setValue(QStringLiteral("storage/dataDevice"), QByteArray("device"));
        old.setValue(QStringLiteral("storage/pendingMedia"), false);
        old.sync();
    }
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto pending = file.readAll();
    file.close();
    const auto beforePending = entries();
    QVERIFY(legacyStorageProblem(path).contains(QStringLiteral("migration")));
    QCOMPARE(entries(), beforePending);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), pending);
    file.close();
    QFile sentinel(sentinelPath);
    QVERIFY(sentinel.open(QIODevice::ReadOnly));
    QCOMPARE(sentinel.readAll(), QByteArray("keep"));
    QCOMPARE(QDir(root.filePath(QStringLiteral("data/nested"))).entryList(QDir::Files), QStringList{"sentinel"});

    const auto link = root.filePath(QStringLiteral("linked.conf"));
    QVERIFY(QFile::link(path, link));
    QVERIFY(!legacyStorageProblem(link).isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), pending);
    file.close();
    const auto parentLink = root.filePath(QStringLiteral("linked-data"));
    QVERIFY(QFile::link(root.filePath(QStringLiteral("data")), parentLink));
    QVERIFY(!legacyStorageProblem(parentLink + QStringLiteral("/missing.conf")).isEmpty());

    const auto corruptPath = root.filePath(QStringLiteral("corrupt.conf"));
    QFile corrupt(corruptPath);
    QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    const QByteArray corruptBytes("[broken\nvalue=untouched\n");
    QCOMPARE(corrupt.write(corruptBytes), corruptBytes.size());
    corrupt.close();
    QVERIFY(!legacyStorageProblem(corruptPath).isEmpty());
    QVERIFY(corrupt.open(QIODevice::ReadOnly));
    QCOMPARE(corrupt.readAll(), corruptBytes);
}

void StorageLocationTest::setupInventoryIsBoundedAndReadOnly()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto inventory = [&] { return inspectSetupInventory(QFile::encodeName(root.path())); };
    const auto entries = [&] { return QDir(root.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); };
    QCOMPARE(inventory(), SetupInventory::Empty);
    QCOMPARE(inspectSetupInventory(QFile::encodeName(root.filePath("missing"))), SetupInventory::Unavailable);
    const auto link = root.filePath("link");
    QVERIFY(QFile::link(root.path(), link));
    QCOMPARE(inspectSetupInventory(QFile::encodeName(link)), SetupInventory::Unavailable);
    QCOMPARE(inspectSetupInventory(QFile::encodeName(link + "/")), SetupInventory::Unavailable);
    QCOMPARE(inspectSetupInventory(QFile::encodeName(link + "/.")), SetupInventory::Unavailable);
    QCOMPARE(inspectSetupInventory("relative"), SetupInventory::Unavailable);
    QCOMPARE(inspectSetupInventory(QByteArray("/x\0/y", 5)), SetupInventory::Unavailable);
    auto nulPath = QFile::encodeName(root.path());
    nulPath.append('\0');
    nulPath.append("/ignored");
    QCOMPARE(inspectSetupInventory(nulPath), SetupInventory::Unavailable);
    QCOMPARE(inspectSetupInventory("."), SetupInventory::Unavailable);
    QVERIFY(QDir(root.path()).mkdir("child"));
    QCOMPARE(inspectSetupInventory(QFile::encodeName(root.filePath("child/.."))), SetupInventory::Unavailable);
    QVERIFY(QDir(root.path()).rmdir("child"));
    QCOMPARE(inventory(), SetupInventory::Review);
    QVERIFY(QFile::remove(link));
    for (const auto &name : {"settings-v1.ini", "setup-v1.record", "osmlin.conf",
                              "settings-v1-generation-orphan"}) {
        const auto path = root.filePath(QString::fromLatin1(name));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(file.write("do not modify"), qint64(13));
        file.close();
        const auto before = entries();
        QCOMPARE(inventory(), SetupInventory::Review);
        QCOMPARE(entries(), before);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("do not modify"));
        file.close();
        QVERIFY(QFile::remove(path));
    }
    QCOMPARE(inventory(), SetupInventory::Empty);
    const auto reserved = root.filePath("settings-v1-generation-orphan");
    QVERIFY(QDir().mkdir(reserved));
    QCOMPARE(inventory(), SetupInventory::Review);
    QVERIFY(QDir().rmdir(reserved));
    QVERIFY(QFile::link(root.filePath("missing"), reserved));
    QCOMPARE(inventory(), SetupInventory::Review);
    QVERIFY(QFile::remove(reserved));
    QFile alias(root.filePath("SETTINGS-V1.INI"));
    QVERIFY(alias.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    alias.close();
    QCOMPARE(inventory(), SetupInventory::Review);
    bool sawEntry = false;
    QCOMPARE(inspectSetupInventoryWith(QFile::encodeName(root.path()), [&](DIR *dir) -> dirent * {
        if (sawEntry) { errno = EIO; return nullptr; }
        auto *entry = ::readdir(dir);
        if (entry && QByteArray(entry->d_name) != "." && QByteArray(entry->d_name) != "..")
            sawEntry = true;
        return entry;
    }), SetupInventory::Unavailable);
    QVERIFY(sawEntry);
    for (int i = 0; i < 4095; ++i) {
        QFile item(root.filePath(QStringLiteral("entry-%1").arg(i)));
        QVERIFY(item.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    }
    // The case-equivalent name plus these files total 4096 entries.
    QCOMPARE(inventory(), SetupInventory::Review);
    QFile excess(reserved);
    QVERIFY(excess.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    excess.close();
    QCOMPARE(inventory(), SetupInventory::Unavailable);
}

void StorageLocationTest::lockedSetupInventoryIsAdvisory()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = QFile::encodeName(root.path());
    QLockFile actual(root.filePath(QStringLiteral("storage.lock")));
    QLockFile different(root.filePath(QStringLiteral("other.lock")));
    QCOMPARE(inspectLockedSetupInventory(path, actual), SetupInventory::Unavailable);
    QVERIFY(different.tryLock());
    QCOMPARE(inspectLockedSetupInventory(path, different), SetupInventory::Unavailable);
    different.unlock();
    QVERIFY(actual.tryLock());
    QCOMPARE(inspectLockedSetupInventory(path, actual), SetupInventory::Empty);
    QFile unknown(root.filePath(QStringLiteral("unknown")));
    QVERIFY(unknown.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    unknown.close();
    QCOMPARE(inspectLockedSetupInventory(path, actual), SetupInventory::Review);
    QVERIFY(QFile::remove(unknown.fileName()));
    QFile legacy(root.filePath(QStringLiteral("osmlin.conf")));
    QVERIFY(legacy.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    legacy.close();
    QCOMPARE(inspectLockedSetupInventory(path, actual), SetupInventory::Review);
    actual.unlock();
    QCOMPARE(inspectLockedSetupInventory(path, actual), SetupInventory::Unavailable);
}

void StorageLocationTest::explicitSettingsFilesAreIndependent()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto oldFile = root.filePath(QStringLiteral("old.conf"));
    const auto newFile = root.filePath(QStringLiteral("settings-v1.ini"));
    {
        QSettings old(oldFile, QSettings::IniFormat);
        old.setValue(QStringLiteral("sentinel"), QStringLiteral("legacy"));
        old.sync();
        QCOMPARE(old.status(), QSettings::NoError);
        QSettings current(newFile, QSettings::IniFormat);
        QVERIFY(!current.contains(QStringLiteral("sentinel")));
        current.setValue(QStringLiteral("fresh"), QStringLiteral("saved"));
        current.sync();
        QCOMPARE(current.status(), QSettings::NoError);
    }
    QSettings old(oldFile, QSettings::IniFormat);
    QSettings reopened(newFile, QSettings::IniFormat);
    QCOMPARE(old.value(QStringLiteral("sentinel")).toString(), QStringLiteral("legacy"));
    QVERIFY(!old.contains(QStringLiteral("fresh")));
    QCOMPARE(reopened.value(QStringLiteral("fresh")).toString(), QStringLiteral("saved"));
    QVERIFY(!reopened.contains(QStringLiteral("sentinel")));
}

void StorageLocationTest::migrationWorker()
{
    const QString root = qEnvironmentVariable("OSMLIN_STORAGE_WORKER_ROOT");
    if (root.isEmpty())
        return;
    QSettings settings(root + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root + "/data");
    connect(&location, &StorageLocation::changed, &location, [&] {
        if (location.busy() && location.progress() > 0) {
            fputs("COPY_STARTED\n", stdout);
            fflush(stdout);
            // Hold the commit point until the parent terminates this process.
            QThread::sleep(60);
        }
    });
    location.migrate();
}

void StorageLocationTest::interruptedProcessCanRetry()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/item", QByteArray(8 * 1024 * 1024, 'x'));
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("OSMLIN_STORAGE_WORKER_ROOT"), root.path());
    process.setProcessEnvironment(env);
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("migrationWorker")});
    QVERIFY(process.waitForStarted());
    QByteArray output;
    while (!output.contains("COPY_STARTED") && process.waitForReadyRead(10000))
        output += process.readAllStandardOutput();
    QVERIFY2(output.contains("COPY_STARTED"), output.constData());
    process.kill();
    QVERIFY(process.waitForFinished());
    QSettings reopened(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation retry(reopened, root.path() + "/data");
    QVERIFY(retry.pending());
    QCOMPARE(retry.dataPath(), root.path() + "/data");
    QVERIFY(QFile::exists(root.path() + "/data/item"));
    QVERIFY(retry.migrate());
    QCOMPARE(QFileInfo(retry.dataPath() + "/item").size(), qint64(8 * 1024 * 1024));
}

void StorageLocationTest::reconnectWorker()
{
    const auto root = qEnvironmentVariable("OSMLIN_STORAGE_RECONNECT_ROOT");
    if (root.isEmpty())
        return;
    const auto selected = qEnvironmentVariable("OSMLIN_STORAGE_RECONNECT_PATH");
    const bool media = qEnvironmentVariable("OSMLIN_STORAGE_RECONNECT_MEDIA") == QStringLiteral("1");
    const bool present = qEnvironmentVariable("OSMLIN_STORAGE_RECONNECT_PRESENT") == QStringLiteral("1");
    QSettings settings(root + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root + "/data");
    const auto selectedPath = [&] { return media ? location.mediaPath() : location.dataPath(); };
    QCOMPARE(selectedPath(), selected);
    QCOMPARE(location.available(), present);
    QCOMPARE(selectedPath(), selected);
    QVERIFY(!location.pending());
    if (present) {
        QFile item(selected + "/item");
        QVERIFY(item.open(QIODevice::ReadOnly));
        QCOMPARE(item.readAll(), QByteArray("saved map data"));
    } else {
        QVERIFY(!QFileInfo::exists(selected));
        QVERIFY(!QFileInfo::exists(root + "/destination"));
    }
}

void StorageLocationTest::migratedStorageReconnectsAcrossProcesses()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/item", "saved map data");
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QVERIFY2(location.migrate(), qPrintable(location.error()));
    const auto selected = location.dataPath();
    QVERIFY(QFileInfo::exists(selected + "/item"));

    const auto runWorker = [&](bool present) {
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_ROOT"), root.path());
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_PATH"), selected);
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_PRESENT"), present ? "1" : "0");
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("reconnectWorker")});
        QVERIFY(child.waitForStarted());
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
    };

    QVERIFY(QDir(root.path()).rename("destination", "disconnected"));
    runWorker(false);
    QVERIFY(!QFileInfo::exists(root.path() + "/destination"));
    QVERIFY(QDir(root.path()).rename("disconnected", "destination"));
    runWorker(true);
    QVERIFY(QFileInfo::exists(root.path() + "/data/item"));
}

void StorageLocationTest::migratedMediaReconnectsAcrossProcesses()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    QVERIFY(QDir(root.filePath("data")).mkdir("avnotes"));
    put(root.filePath("data/avnotes/item"), "saved map data");
    QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
    StorageLocation location(settings, root.filePath("data"));
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), true));
    QVERIFY2(location.migrate(), qPrintable(location.error()));
    const auto selected = location.mediaPath();
    const auto runWorker = [&](bool present) {
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_ROOT"), root.path());
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_PATH"), selected);
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_MEDIA"), QStringLiteral("1"));
        env.insert(QStringLiteral("OSMLIN_STORAGE_RECONNECT_PRESENT"), present ? "1" : "0");
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("reconnectWorker")});
        QVERIFY(child.waitForStarted());
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
    };
    QVERIFY(QDir(root.path()).rename("destination", "disconnected"));
    runWorker(false);
    QVERIFY(!QFileInfo::exists(root.filePath("destination")));
    QVERIFY(QDir(root.path()).rename("disconnected", "destination"));
    runWorker(true);
    QVERIFY(QFileInfo::exists(root.filePath("data/avnotes/item")));
}
