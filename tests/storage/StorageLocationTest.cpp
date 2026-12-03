#include "storage/StorageLocation.h"

#include <QDir>
#include <QFile>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtTest>

class StorageLocationTest : public QObject {
    Q_OBJECT
private slots:
    void migrateAndReopen();
    void mediaAndMountFailure();
    void cancellationPreservesPending();
    void interruptedCopyCanRetryAfterReopen();
    void separateMediaSurvivesDataMove();
    void rejectsUnavailableAndReentrantChanges();
    void mediaFailureAndRetry();
};

static void put(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), qint64(data.size()));
}

void StorageLocationTest::migrateAndReopen()
{
    QTemporaryDir root;
    QVERIFY(QDir(root.path()).mkdir("old"));
    QVERIFY(QDir(root.path()).mkdir("destination"));
    QVERIFY(QDir(root.path() + "/old").mkdir("maps"));
    put(root.path() + "/old/maps/a.obf", "map");
    QSettings settings(root.path() + "/settings.ini", QSettings::IniFormat);
    settings.setValue("travel/books", QStringList{root.path() + "/old/maps/book.travel.obf"});
    StorageLocation location(settings, root.path() + "/old");
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/destination"), false));
    QVERIFY(location.pending());
    QVERIFY(location.migrate());
    QVERIFY(!location.pending());
    QVERIFY(QFile::exists(location.dataPath() + "/maps/a.obf"));
    QVERIFY(QFile::exists(root.path() + "/old/maps/a.obf"));
    QCOMPARE(settings.value("travel/books").toStringList().first(), location.dataPath() + "/maps/book.travel.obf");
    QSettings reopened(root.path() + "/settings.ini", QSettings::IniFormat);
    StorageLocation restored(reopened, root.path() + "/old");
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
    QVERIFY(location.schedule(QUrl::fromLocalFile(root.path() + "/media"), true));
    QVERIFY(location.migrate());
    QVERIFY(QFile::exists(location.mediaPath() + "/photo.jpg"));
    QVERIFY(QFile::exists(root.path() + "/data/avnotes/photo.jpg"));
    settings.setValue("storage/mediaDevice", QByteArray("not-the-mounted-device"));
    QVERIFY(!location.available());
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
    location.cancelPending();
    QVERIFY(!location.pending());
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

QTEST_GUILESS_MAIN(StorageLocationTest)
#include "StorageLocationTest.moc"
