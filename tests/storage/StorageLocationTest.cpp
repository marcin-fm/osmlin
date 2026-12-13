#include "storage/StorageLocation.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

class StorageLocationTest : public QObject {
    Q_OBJECT
private slots:
    void migrateAndReopen();
    void mediaAndMountFailure();
    void cancellationPreservesPending();
    void cancellationAtCommitPreservesFiles();
    void deathAtCommitCanRetry();
    void destinationLostAtCommitCanRetry();
    void commitBarrierWorker();
    void interruptedCopyCanRetryAfterReopen();
    void separateMediaSurvivesDataMove();
    void rejectsUnavailableAndReentrantChanges();
    void rejectedSelectionPreservesPending_data();
    void rejectedSelectionPreservesPending();
    void mediaFailureAndRetry();
    void settingsFailureDoesNotSchedule();
    void settingsFailureAtCommitPreservesOriginal();
    void destinationDisappearsDuringCopy();
    void interruptedProcessCanRetry();
    void migrationWorker();
    void migratedStorageReconnectsAcrossProcesses();
    void migratedMediaReconnectsAcrossProcesses();
    void retryRejectsWrongDeviceAfterReopen();
    void missingSelectedStorageReconnects_data();
    void missingSelectedStorageReconnects();
    void pendingDestinationReconnectsAfterReopen();
    void reconnectWorker();
    void reportsStorageCapacity();
    void rejectsReplacedStorageRootsAfterReopen();
    void rejectedSameNameKeepsSelectedAfterReopen_data();
    void rejectedSameNameKeepsSelectedAfterReopen();
    void escapedLocalUrlRoundTrip_data();
    void escapedLocalUrlRoundTrip();
};

void StorageLocationTest::escapedLocalUrlRoundTrip_data()
{
    QTest::addColumn<bool>("media");
    QTest::newRow("data") << false;
    QTest::newRow("media") << true;
}

void StorageLocationTest::escapedLocalUrlRoundTrip()
{
    QFETCH(bool, media);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString source = root.filePath("data");
    const QString destination = root.filePath(QString::fromUtf8("portal dir # % \xc3\xa9"));
    QVERIFY(QDir().mkpath(source + "/avnotes"));
    QVERIFY(QDir().mkpath(destination));
    QFile marker(source + (media ? "/avnotes/item" : "/item"));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    QCOMPARE(marker.write("saved"), qint64(5));
    marker.close();
    const QUrl original = QUrl::fromLocalFile(destination);
    const QByteArray encoded = original.toEncoded();
    QVERIFY(encoded.contains("%23"));
    QVERIFY(encoded.contains("%25"));
    QVERIFY(encoded.contains("%C3%A9"));
    const QUrl returned = QUrl::fromEncoded(encoded);
    QCOMPARE(returned.toLocalFile(), destination);
    const QString settingsPath = root.filePath("settings.ini");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, source);
        QVERIFY2(location.schedule(returned, media), qPrintable(location.error()));
        QCOMPARE(settings.value("storage/pendingParent").toString(), QFileInfo(destination).canonicalFilePath());
        QCOMPARE(settings.value("storage/pendingMedia").toBool(), media);
    }
    QString migrated;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, source);
        QVERIFY(location.pending());
        QCOMPARE(settings.value("storage/pendingParent").toString(), QFileInfo(destination).canonicalFilePath());
        QCOMPARE(settings.value("storage/pendingMedia").toBool(), media);
        QVERIFY2(location.migrate(), qPrintable(location.error()));
        migrated = media ? location.mediaPath() : location.dataPath();
        QCOMPARE(QFileInfo(migrated).dir().canonicalPath(), QFileInfo(destination).canonicalFilePath());
        QVERIFY(!location.pending());
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    StorageLocation restored(settings, source);
    QCOMPARE(media ? restored.mediaPath() : restored.dataPath(), migrated);
    QVERIFY(restored.available());
    QVERIFY(!restored.pending());
    QFile copied(migrated + "/item");
    QVERIFY(copied.open(QIODevice::ReadOnly));
    QCOMPARE(copied.readAll(), QByteArray("saved"));
}

void StorageLocationTest::rejectedSameNameKeepsSelectedAfterReopen_data()
{
    QTest::addColumn<bool>("media");
    QTest::newRow("data") << false;
    QTest::newRow("media") << true;
}

void StorageLocationTest::rejectedSameNameKeepsSelectedAfterReopen()
{
    QFETCH(bool, media);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.filePath("data/avnotes")));
    QVERIFY(QDir().mkpath(root.filePath("destination")));
    QVERIFY(QDir().mkpath(root.filePath("other")));
    const QString settingsPath = root.filePath("settings.ini");
    QString selected;
    QString nested;
    QString sibling;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), media));
        QVERIFY2(location.migrate(), qPrintable(location.error()));
        selected = media ? location.mediaPath() : location.dataPath();
        const QString name = QFileInfo(selected).fileName();
        nested = QDir(selected).filePath(name);
        sibling = root.filePath("other/" + name);
        QVERIFY(QDir().mkpath(nested));
        QVERIFY(QDir().mkpath(sibling));
        QFile marker(QDir(selected).filePath("item"));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        QCOMPARE(marker.write("saved"), qint64(5));
        marker.close();
        QVERIFY(!location.schedule(QUrl::fromLocalFile(nested), media));
        QVERIFY(!location.pending());
        QCOMPARE(media ? location.mediaPath() : location.dataPath(), selected);
    }
    QSettings reopened(settingsPath, QSettings::IniFormat);
    StorageLocation restored(reopened, root.filePath("data"));
    QCOMPARE(media ? restored.mediaPath() : restored.dataPath(), selected);
    QVERIFY(restored.available());
    QVERIFY(!restored.pending());
    QFile marker(QDir(selected).filePath("item"));
    QVERIFY(marker.open(QIODevice::ReadOnly));
    QCOMPARE(marker.readAll(), QByteArray("saved"));
    QVERIFY2(restored.schedule(QUrl::fromLocalFile(sibling), media), qPrintable(restored.error()));
    QCOMPARE(reopened.value("storage/pendingParent").toString(), QFileInfo(sibling).canonicalFilePath());
    QCOMPARE(media ? restored.mediaPath() : restored.dataPath(), selected);
}

void StorageLocationTest::reportsStorageCapacity()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
    StorageLocation location(settings, root.filePath("data"));
    const QStorageInfo mount(root.path());
    QVERIFY(mount.isValid() && mount.isReady());
    const QString capacity = location.pathSpaceDescription(root.path());
    QVERIFY(!capacity.isEmpty());
    QCOMPARE(location.pathSpaceDescription(root.filePath("absent/nested")), capacity);
    QCOMPARE(location.spaceDescription(QUrl::fromLocalFile(root.path())), capacity);
    QVERIFY(location.pathSpaceDescription(QStringLiteral("relative/path")).isEmpty());
    QVERIFY(location.spaceDescription(QUrl(QStringLiteral("https://example.com"))).isEmpty());
}

static void put(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), qint64(data.size()));
}

void StorageLocationTest::rejectsReplacedStorageRootsAfterReopen()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("media"));
    QVERIFY(QDir(root.path()).mkdir("outside"));
    const auto settingsPath = root.filePath("settings.ini");
    const auto data = root.filePath("data");
    const auto media = root.filePath("media");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue("storage/data", data);
        settings.setValue("storage/dataDevice", QStorageInfo(data).device());
        settings.setValue("storage/media", media);
        settings.setValue("storage/mediaDevice", QStorageInfo(media).device());
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    StorageLocation location(settings, root.filePath("default"));
    QVERIFY(location.available());
    QVERIFY(QDir(root.path()).rename("data", "data-original"));
    QVERIFY(QFile::link(root.filePath("outside"), data));
    QVERIFY(!location.available());
    QCOMPARE(location.dataPath(), data);
    QVERIFY(QFile::remove(data));
    QVERIFY(QDir(root.path()).rename("data-original", "data"));
    QVERIFY(location.available());
    QVERIFY(QDir(root.path()).rename("media", "media-original"));
    QVERIFY(QFile::link(root.filePath("outside"), media));
    QVERIFY(!location.available());
    QCOMPARE(location.mediaPath(), media);
    QVERIFY(QFile::remove(media));
    QVERIFY(QDir(root.path()).rename("media-original", "media"));
    QVERIFY(location.available());
}

void StorageLocationTest::migrateAndReopen()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("old"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    QVERIFY(QDir(root.path() + "/old").mkdir("maps"));
    put(root.path() + "/old/maps/a.obf", "map");
    put(root.path() + "/old/maps/sky.stardb", "stars");
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    settings.setValue("travel/books", QStringList{root.path() + "/old/maps/book.travel.obf"});
    settings.setValue("astronomy/catalogPath", root.path() + "/old/maps/sky.stardb");
    settings.setValue("weather/file", root.path() + "/old/weather/current.sqlite");
    const QVariantMap regions{
        {"local", QVariantMap{{"path", root.path() + "/old/weather/local.sqlite"}, {"title", "Local"}, {"requestedTimes", 12}}},
        {"external", QVariantMap{{"path", root.path() + "/old-sibling/external.sqlite"}, {"title", "External"}}}
    };
    settings.setValue("weatherRegions/installed", regions);
    settings.setValue("map/resourceRoot", root.path() + "/old");
    settings.setValue("profiles/paths", QStringList{root.path() + "/old",
                                                    root.path() + "/old/maps/a.obf",
                                                    root.path() + "/old-sibling/file"});
    settings.setValue("quickActions/car/options/tracks.showhide",
                      QStringList{root.path() + "/old/maps/a.gpx", root.path() + "/old-sibling/external.gpx"});
    settings.setValue("quickActions/bike/savedOptions/gpx.add",
                      QVariantMap{{"track", root.path() + "/old/maps/b.gpx"}, {"other", "preserved"}});
    StorageLocation location(settings, root.path() + "/old");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QVERIFY(location.pending());
    QVERIFY(location.migrate());
    QVERIFY(!location.pending());
    QVERIFY(QFile::exists(location.dataPath() + "/maps/a.obf"));
    QVERIFY(QFile::exists(root.path() + "/old/maps/a.obf"));
    QCOMPARE(settings.value("travel/books").toStringList().first(), location.dataPath() + "/maps/book.travel.obf");
    QCOMPARE(settings.value("astronomy/catalogPath").toString(), location.dataPath() + "/maps/sky.stardb");
    QCOMPARE(settings.value("map/resourceRoot").toString(), location.dataPath());
    QCOMPARE(settings.value("profiles/paths").toStringList(),
             (QStringList{location.dataPath(), location.dataPath() + "/maps/a.obf",
                          root.path() + "/old-sibling/file"}));
    QSettings reopened(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation restored(reopened, root.path() + "/old");
    QCOMPARE(reopened.value("astronomy/catalogPath").toString(), location.dataPath() + "/maps/sky.stardb");
    QCOMPARE(reopened.value("map/resourceRoot").toString(), location.dataPath());
    QCOMPARE(reopened.value("weather/file").toString(), location.dataPath() + "/weather/current.sqlite");
    auto expectedRegions = regions;
    auto local = expectedRegions.value("local").toMap();
    local.insert("path", location.dataPath() + "/weather/local.sqlite");
    expectedRegions.insert("local", local);
    QCOMPARE(reopened.value("weatherRegions/installed").toMap(), expectedRegions);
    QCOMPARE(reopened.value("profiles/paths").toStringList(),
             settings.value("profiles/paths").toStringList());
    QCOMPARE(reopened.value("quickActions/car/options/tracks.showhide").toStringList(),
             (QStringList{location.dataPath() + "/maps/a.gpx", root.path() + "/old-sibling/external.gpx"}));
    QCOMPARE(reopened.value("quickActions/bike/savedOptions/gpx.add").toMap(),
             (QVariantMap{{"track", location.dataPath() + "/maps/b.gpx"}, {"other", "preserved"}}));
    QCOMPARE(restored.dataPath(), location.dataPath());
    QVERIFY(restored.available());
}

void StorageLocationTest::mediaAndMountFailure()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("media"));
    QVERIFY(QDir(root.path() + "/data").mkdir("avnotes"));
    put(root.path() + "/data/avnotes/photo.jpg", "image");
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(!location.schedule(QUrl::fromLocalFile(root.path() + "/data"), false));
    if (QFileInfo(QStringLiteral("/")).isWritable()) {
        QVERIFY(!location.schedule(QUrl::fromLocalFile(QStringLiteral("/")), false));
        QVERIFY(location.error().contains(QStringLiteral("outside")));
        QVERIFY(!location.pending());
    }
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/media"), true));
    QVERIFY(location.migrate());
    QVERIFY(QFile::exists(location.mediaPath() + "/photo.jpg"));
    QVERIFY(QFile::exists(root.path() + "/data/avnotes/photo.jpg"));
    settings.setValue("storage/mediaDevice", QByteArray("not-the-mounted-device"));
    QVERIFY(!location.available());
}

void StorageLocationTest::retryRejectsWrongDeviceAfterReopen()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath("data/item"), "original");
    const auto settingsFile = root.filePath("settings.ini");
    QString selected;
    QByteArray device;
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
        QVERIFY2(location.migrate(), qPrintable(location.error()));
        selected = location.dataPath();
        device = settings.value("storage/dataDevice").toByteArray();
        QVERIFY(!device.isEmpty());
        settings.setValue("storage/dataDevice", device + "-different");
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QSettings reopened(settingsFile, QSettings::IniFormat);
    StorageLocation restored(reopened, root.filePath("data"));
    QVERIFY(!restored.retryAvailable());
    QVERIFY(!restored.error().isEmpty());
    QCOMPARE(restored.dataPath(), selected);
    QVERIFY(QFileInfo::exists(root.filePath("data/item")));
    reopened.setValue("storage/dataDevice", device);
    reopened.sync();
    QCOMPARE(reopened.status(), QSettings::NoError);
    QVERIFY(restored.retryAvailable());
    QVERIFY(restored.error().isEmpty());
    QCOMPARE(restored.dataPath(), selected);
    QFile migrated(selected + "/item");
    QVERIFY(migrated.open(QIODevice::ReadOnly));
    QCOMPARE(migrated.readAll(), QByteArray("original"));
}

void StorageLocationTest::missingSelectedStorageReconnects_data()
{
    QTest::addColumn<bool>("media");
    QTest::newRow("data") << false;
    QTest::newRow("media") << true;
}

void StorageLocationTest::missingSelectedStorageReconnects()
{
    QFETCH(bool, media);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.filePath("data/avnotes")));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath(media ? "data/avnotes/item" : "data/item"), "original");
    const auto settingsFile = root.filePath("settings.ini");
    QString selected;
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), media));
        QVERIFY2(location.migrate(), qPrintable(location.error()));
        selected = media ? location.mediaPath() : location.dataPath();
    }
    QVERIFY(QDir(root.path()).rename("destination", "disconnected"));
    QSettings settings(settingsFile, QSettings::IniFormat);
    StorageLocation restored(settings, root.filePath("data"));
    QVERIFY(!restored.retryAvailable());
    QVERIFY(!restored.error().isEmpty());
    QCOMPARE(media ? restored.mediaPath() : restored.dataPath(), selected);
    QVERIFY(!QFileInfo::exists(root.filePath("destination")));
    QVERIFY(QDir(root.path()).rename("disconnected", "destination"));
    QVERIFY(restored.retryAvailable());
    QVERIFY(restored.error().isEmpty());
    QCOMPARE(media ? restored.mediaPath() : restored.dataPath(), selected);
    QFile item(selected + "/item");
    QVERIFY(item.open(QIODevice::ReadOnly));
    QCOMPARE(item.readAll(), QByteArray("original"));
}

void StorageLocationTest::pendingDestinationReconnectsAfterReopen()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath("data/item"), "original");
    const auto settingsFile = root.filePath("settings.ini");
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
    }
    QVERIFY(QDir(root.path()).rename("destination", "disconnected"));
    QSettings reopened(settingsFile, QSettings::IniFormat);
    StorageLocation restored(reopened, root.filePath("data"));
    QVERIFY(restored.pending());
    QVERIFY(!restored.migrate());
    QVERIFY(restored.pending());
    QCOMPARE(restored.dataPath(), root.filePath("data"));
    QVERIFY(!QFileInfo::exists(root.filePath("destination")));
    QVERIFY(QFileInfo::exists(root.filePath("data/item")));
    QVERIFY(QDir(root.path()).rename("disconnected", "destination"));
    QVERIFY2(restored.migrate(), qPrintable(restored.error()));
    QVERIFY(!restored.pending());
    QFile migrated(restored.dataPath() + "/item");
    QVERIFY(migrated.open(QIODevice::ReadOnly));
    QCOMPARE(migrated.readAll(), QByteArray("original"));
    QVERIFY(QFileInfo::exists(root.filePath("data/item")));
}

void StorageLocationTest::cancellationPreservesPending()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/large", QByteArray(2 * 1024 * 1024, 'x'));
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QObject::connect(&location, &StorageLocation::changed, &location, [&] {
        if (location.busy()) location.cancelCopy();
    });
    QVERIFY(!location.migrate());
    QVERIFY(location.pending());
    QCOMPARE(location.dataPath(), root.path() + "/data");
    QVERIFY(QFile::exists(root.path() + "/data/large"));
    QVERIFY(location.cancelPending());
    QVERIFY(!location.pending());
    QSettings reopened(root.path() + "/settings.ini", QSettings::IniFormat);
    QVERIFY(!StorageLocation(reopened, root.path() + "/data").pending());
}

void StorageLocationTest::cancellationAtCommitPreservesFiles()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath("data/item"), "source contents");
    const auto settingsFile = root.filePath("settings.ini");
    QString abandoned;
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
        location.setBeforeCommitForTest([&](const QString &target) {
            abandoned = target;
            location.cancelCopy();
        });
        QVERIFY(!location.migrate());
        QVERIFY(!abandoned.isEmpty());
        QVERIFY(location.pending());
        QCOMPARE(location.dataPath(), root.filePath("data"));
    }
    QFile copy(abandoned + "/item");
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), QByteArray("source contents"));
    QSettings settings(settingsFile, QSettings::IniFormat);
    StorageLocation reopened(settings, root.filePath("data"));
    QVERIFY(reopened.pending());
    QCOMPARE(reopened.dataPath(), root.filePath("data"));
    QVERIFY2(reopened.migrate(), qPrintable(reopened.error()));
    QFile original(root.filePath("data/item"));
    QFile retried(reopened.dataPath() + "/item");
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(retried.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("source contents"));
    QCOMPARE(retried.readAll(), QByteArray("source contents"));
    QVERIFY(QFile::exists(abandoned + "/item"));
}

void StorageLocationTest::destinationLostAtCommitCanRetry()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath("data/item"), "source contents");
    const auto settingsFile = root.filePath("settings.ini");
    QString displaced;
    bool renamed = false;
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
        location.setBeforeCommitForTest([&](const QString &target) {
            displaced = target + "-displaced";
            renamed = QDir().rename(target, displaced);
        });
        QVERIFY(!location.migrate());
        QVERIFY(renamed);
        QVERIFY(location.pending());
        QCOMPARE(location.dataPath(), root.filePath("data"));
    }
    QFile completed(displaced + "/item");
    QVERIFY(completed.open(QIODevice::ReadOnly));
    QCOMPARE(completed.readAll(), QByteArray("source contents"));
    QSettings settings(settingsFile, QSettings::IniFormat);
    StorageLocation reopened(settings, root.filePath("data"));
    QVERIFY(reopened.pending());
    QCOMPARE(reopened.dataPath(), root.filePath("data"));
    QVERIFY2(reopened.migrate(), qPrintable(reopened.error()));
    QFile original(root.filePath("data/item"));
    QFile retried(reopened.dataPath() + "/item");
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(retried.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("source contents"));
    QCOMPARE(retried.readAll(), QByteArray("source contents"));
    QVERIFY(QFile::exists(displaced + "/item"));
}

void StorageLocationTest::commitBarrierWorker()
{
    const QString root = qEnvironmentVariable("OSMLIN_STORAGE_COMMIT_ROOT");
    if (root.isEmpty())
        return;
    QSettings settings(root + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root + "/data");
    location.setBeforeCommitForTest([](const QString &target) {
        fprintf(stdout, "COMMIT_BARRIER %s\n", qPrintable(target));
        fflush(stdout);
        QThread::sleep(60);
    });
    location.migrate();
}

void StorageLocationTest::deathAtCommitCanRetry()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.filePath("data/item"), "source contents");
    {
        QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
    }
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("OSMLIN_STORAGE_COMMIT_ROOT"), root.path());
    process.setProcessEnvironment(env);
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("commitBarrierWorker")});
    QVERIFY(process.waitForStarted());
    QByteArray output;
    while (!output.contains("COMMIT_BARRIER ") && process.waitForReadyRead(10000))
        output += process.readAllStandardOutput();
    const auto start = output.indexOf("COMMIT_BARRIER ");
    QVERIFY2(start >= 0, output.constData());
    const auto line = output.mid(start).split('\n').first();
    const QString abandoned = QString::fromLocal8Bit(line.mid(int(sizeof("COMMIT_BARRIER ") - 1)));
    QVERIFY(abandoned.startsWith(root.filePath("destination") + "/"));
    QFile copy(abandoned + "/item");
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), QByteArray("source contents"));
    process.kill();
    QVERIFY(process.waitForFinished());
    QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
    StorageLocation reopened(settings, root.filePath("data"));
    QVERIFY(reopened.pending());
    QCOMPARE(reopened.dataPath(), root.filePath("data"));
    QVERIFY2(reopened.migrate(), qPrintable(reopened.error()));
    QFile original(root.filePath("data/item"));
    QFile retried(reopened.dataPath() + "/item");
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(retried.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("source contents"));
    QCOMPARE(retried.readAll(), QByteArray("source contents"));
    QVERIFY(QFile::exists(abandoned + "/item"));
}

void StorageLocationTest::interruptedCopyCanRetryAfterReopen()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/item", QByteArray(2 * 1024 * 1024, 'x'));
    const auto settingsFile = root.path() + "/settings.ini";
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        StorageLocation location(settings, root.path() + "/data");
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
        QObject::connect(&location, &StorageLocation::changed, &location, [&] {
            if (location.busy()) location.cancelCopy();
        });
        QVERIFY(!location.migrate());
        QVERIFY(location.pending());
    }
    QSettings settings(settingsFile, QSettings::IniFormat);
    StorageLocation reopened(settings, root.path() + "/data");
    QVERIFY(reopened.pending());
    QVERIFY(reopened.migrate());
    QCOMPARE(QFileInfo(reopened.dataPath() + "/item").size(), qint64(2 * 1024 * 1024));
    QVERIFY(QFile::exists(root.path() + "/data/item"));
}

void StorageLocationTest::separateMediaSurvivesDataMove()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("media"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    QVERIFY(QDir(root.path() + "/data").mkdir("avnotes"));
    put(root.path() + "/data/avnotes/photo.jpg", "photo");
    const auto settingsFile = root.path() + "/settings.ini";
    QSettings settings(settingsFile, QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/media"), true));
    QVERIFY(location.migrate());
    const auto media = location.mediaPath();
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QVERIFY(location.migrate());
    QSettings reopenedSettings(settingsFile, QSettings::IniFormat);
    StorageLocation reopened(reopenedSettings, root.path() + "/data");
    QCOMPARE(reopened.mediaPath(), media);
    QVERIFY(QFile::exists(reopened.mediaPath() + "/photo.jpg"));
    QVERIFY(reopened.available());
}

void StorageLocationTest::rejectsUnavailableAndReentrantChanges()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/item", "file");
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(!location.schedule(QUrl::fromLocalFile(root.path() + "/missing"), false));
    if (QFileInfo("/sys").isDir())
        QVERIFY(!location.schedule(QUrl::fromLocalFile("/sys"), false));
    const auto destination = QUrl::fromLocalFile(root.path() + "/destination");
    QVERIFY(location.schedule(destination, false));
    bool checked = false;
    QObject::connect(&location, &StorageLocation::changed, &location, [&] {
        if (location.busy() && !checked) {
            checked = true;
            QVERIFY(!location.schedule(destination, false));
            QVERIFY(!location.migrate());
        }
    });
    QVERIFY(location.migrate());
    QVERIFY(checked);
}

void StorageLocationTest::rejectedSelectionPreservesPending_data()
{
    QTest::addColumn<bool>("media");
    QTest::newRow("data") << false;
    QTest::newRow("media") << true;
}

void StorageLocationTest::rejectedSelectionPreservesPending()
{
    QFETCH(bool, media);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.filePath("data/avnotes")));
    QVERIFY(QDir().mkpath(root.filePath("destination")));
    const auto source = root.filePath(media ? "data/avnotes/item" : "data/item");
    put(source, "original");
    const auto settingsPath = root.filePath("settings.ini");
    const auto destination = root.filePath("destination");
    QVariant oldParent, oldDevice, oldMedia;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, root.filePath("data"));
        QVERIFY(location.schedule(QUrl::fromLocalFile(destination), media));
        oldParent = settings.value("storage/pendingParent");
        oldDevice = settings.value("storage/pendingDevice");
        oldMedia = settings.value("storage/pendingMedia");
        QVERIFY(oldParent.isValid());
        QVERIFY(oldDevice.isValid());
        QVERIFY(oldMedia.isValid());
        QVERIFY(!location.schedule(QUrl::fromLocalFile(root.filePath("missing")), !media));
        QVERIFY(location.pending());
        QCOMPARE(settings.value("storage/pendingParent"), oldParent);
        QCOMPARE(settings.value("storage/pendingDevice"), oldDevice);
        QCOMPARE(settings.value("storage/pendingMedia"), oldMedia);
    }
    QSettings reopened(settingsPath, QSettings::IniFormat);
    StorageLocation restored(reopened, root.filePath("data"));
    QVERIFY(restored.pending());
    QCOMPARE(reopened.value("storage/pendingParent"), oldParent);
    QCOMPARE(reopened.value("storage/pendingDevice"), oldDevice);
    QCOMPARE(reopened.value("storage/pendingMedia"), oldMedia);
    QVERIFY2(restored.migrate(), qPrintable(restored.error()));
    QVERIFY(!restored.pending());
    const auto selected = media ? restored.mediaPath() : restored.dataPath();
    QCOMPARE(QFileInfo(selected).absolutePath(), destination);
    QFile copy(QDir(selected).filePath("item"));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), QByteArray("original"));
    QVERIFY(QFileInfo::exists(source));
}

void StorageLocationTest::mediaFailureAndRetry()
{
    QTemporaryDir root;
    QVERIFY(QDir().mkpath(root.path() + "/data/avnotes"));
    QVERIFY(QDir().mkpath(root.path() + "/destination"));
    const auto source = root.path() + "/data/avnotes/note.jpg";
    put(source, QByteArray(2 * 1024 * 1024, 'x'));
    const auto settingsPath = root.path() + "/settings.ini";
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, root.path() + "/data");
        QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), true));
        QObject::connect(&location, &StorageLocation::changed, &location, [&] {
            if (location.busy()) location.cancelCopy();
        });
        QVERIFY(!location.migrate());
        QVERIFY(location.pending());
        QCOMPARE(location.mediaPath(), root.path() + "/data/avnotes");
        QVERIFY(QFileInfo::exists(source));
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation location(settings, root.path() + "/data");
        settings.setValue("storage/pendingDevice", QByteArray("wrong-device"));
        QVERIFY(!location.migrate());
        QVERIFY(location.pending());
        QCOMPARE(location.mediaPath(), root.path() + "/data/avnotes");
        settings.setValue("storage/pendingDevice", QStorageInfo(root.path() + "/destination").device());
        QVERIFY2(location.migrate(), qPrintable(location.error()));
        QCOMPARE(QFileInfo(location.mediaPath() + "/note.jpg").size(), qint64(2 * 1024 * 1024));
        QVERIFY(QFileInfo::exists(source));
    }
}

void StorageLocationTest::settingsFailureDoesNotSchedule()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    if (!QFileInfo("/sys").isDir())
        QSKIP("No read-only sysfs available.");
    QSettings settings(QStringLiteral("/sys/osmlin-storage-test/settings.ini"), QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(!location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QCOMPARE(settings.status(), QSettings::AccessError);
    QVERIFY(!location.pending());
    QVERIFY(location.error().contains(QStringLiteral("save"), Qt::CaseInsensitive));
}

void StorageLocationTest::settingsFailureAtCommitPreservesOriginal()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    QVERIFY(QDir(root.path()).mkdir("settings"));
    put(root.path() + "/data/item", QByteArray(8 * 1024 * 1024, 'x'));
    const auto settingsPath = root.path() + "/settings/storage.ini";
    QSettings settings(settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("travel/books"), QStringList{root.path() + "/data/old.obf"});
    settings.setValue(QStringLiteral("quickActions/car/options/tracks.showhide"), QStringList{root.path() + "/data/old.gpx"});
    settings.setValue(QStringLiteral("quickActions/car/savedOptions/gpx.add"), QVariantMap{{"track", root.path() + "/data/old.gpx"}});
    settings.sync();
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    bool displaced = false;
    connect(&location, &StorageLocation::changed, &location, [&] {
        if (location.busy() && !displaced) {
            settings.setValue(QStringLiteral("unrelated/newDuringCopy"), QStringLiteral("retained"));
            settings.setValue(QStringLiteral("travel/books"), QStringList{root.path() + "/data/new.obf"});
            displaced = QDir(root.path()).rename("settings", "settings-saved");
            if (displaced)
                QVERIFY(QFile::link(QStringLiteral("/sys"), root.path() + "/settings"));
        }
    });
    QVERIFY(!location.migrate());
    QVERIFY(displaced);
    QCOMPARE(settings.status(), QSettings::AccessError);
    QCOMPARE(location.dataPath(), root.path() + "/data");
    QVERIFY(location.pending());
    QCOMPARE(settings.value(QStringLiteral("unrelated/newDuringCopy")).toString(), QStringLiteral("retained"));
    QCOMPARE(settings.value(QStringLiteral("travel/books")).toStringList(),
             QStringList{root.path() + "/data/new.obf"});
    QCOMPARE(settings.value(QStringLiteral("quickActions/car/options/tracks.showhide")).toStringList(),
             QStringList{root.path() + "/data/old.gpx"});
    QCOMPARE(settings.value(QStringLiteral("quickActions/car/savedOptions/gpx.add")).toMap(),
             (QVariantMap{{"track", root.path() + "/data/old.gpx"}}));
    QVERIFY(location.error().contains(QStringLiteral("save"), Qt::CaseInsensitive));
    QVERIFY(QFile::exists(root.path() + "/data/item"));
    QVERIFY(QFile::remove(root.path() + "/settings"));
    QVERIFY(QDir(root.path()).rename("settings-saved", "settings"));
    QSettings reopened(settingsPath, QSettings::IniFormat);
    StorageLocation retry(reopened, root.path() + "/data");
    QCOMPARE(retry.dataPath(), root.path() + "/data");
    QVERIFY(retry.pending());
    QVERIFY2(retry.migrate(), qPrintable(retry.error()));
    QVERIFY(QFile::exists(retry.dataPath() + "/item"));
    QSettings afterRetry(settingsPath, QSettings::IniFormat);
    QCOMPARE(afterRetry.value(QStringLiteral("quickActions/car/options/tracks.showhide")).toStringList(),
             QStringList{retry.dataPath() + "/old.gpx"});
    QCOMPARE(afterRetry.value(QStringLiteral("quickActions/car/savedOptions/gpx.add")).toMap(),
             (QVariantMap{{"track", retry.dataPath() + "/old.gpx"}}));
}

void StorageLocationTest::destinationDisappearsDuringCopy()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("data"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    put(root.path() + "/data/item", QByteArray(8 * 1024 * 1024, 'x'));
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation location(settings, root.path() + "/data");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    bool removed = false;
    connect(&location, &StorageLocation::changed, &location, [&] {
        if (location.busy() && !removed)
            removed = QDir(root.path()).rename("destination", "disconnected");
    });
    QVERIFY(!location.migrate());
    QVERIFY(removed);
    QVERIFY(location.pending());
    QCOMPARE(location.dataPath(), root.path() + "/data");
    QVERIFY(location.error().contains("unavailable"));
    QVERIFY(QFile::exists(root.path() + "/data/item"));
    QVERIFY(QDir(root.path()).rename("disconnected", "destination"));
    QVERIFY(location.migrate());
    QVERIFY(QFile::exists(location.dataPath() + "/item"));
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

QTEST_GUILESS_MAIN(StorageLocationTest)
#include "StorageLocationTest.moc"
