#include "storage/StorageLocation.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

class StorageMigrationUiTest : public QObject {
    Q_OBJECT
private slots:
    void progressAndCancelWithTouch();
    void disconnectedDestinationCanRetryWithTouch();
    void disconnectedActiveLocationCanRetryWithTouch();
    void insufficientSpaceCanRetryWithTouch();
};

void StorageMigrationUiTest::progressAndCancelWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    QVERIFY(QDir().mkpath(directory.filePath("destination")));
    QFile source(directory.filePath("data/large"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray block(1024 * 1024, 'x');
    for (int i = 0; i < 128; ++i)
        QCOMPARE(source.write(block), qint64(block.size()));
    source.close();
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    QVERIFY(storage.schedule(QUrl::fromLocalFile(directory.filePath("destination")), false));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
    engine.load(QUrl::fromLocalFile(QStringLiteral(STORAGE_MIGRATION_QML)));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    bool sentCancel = false;
    connect(&storage, &StorageLocation::changed, window, [&] {
        auto *progress = window->findChild<QQuickItem *>("storageMigrationProgress");
        auto *cancel = window->findChild<QQuickItem *>("storageCancelCopy");
        if (!sentCancel && storage.busy() && storage.progress() > 0
            && progress && progress->isVisible() && cancel && cancel->isVisible()) {
            auto *accessible = QAccessible::queryAccessibleInterface(progress);
            QVERIFY(accessible);
            QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Storage copy progress"));
            sentCancel = true;
            const auto screenshot = qEnvironmentVariable("OSMLIN_STORAGE_SCREENSHOT");
            if (!screenshot.isEmpty())
                QVERIFY(window->grabWindow().save(screenshot));
            tap(cancel);
        }
    });
    auto *start = window->findChild<QQuickItem *>("storageCopyButton");
    QVERIFY(start && start->isVisible());
    tap(start);
    QVERIFY(sentCancel);
    QVERIFY(storage.pending());
    QVERIFY(!storage.busy());
    QCOMPARE(storage.dataPath(), directory.filePath("data"));
    QVERIFY(QFile::exists(directory.filePath("data/large")));
    QVERIFY(storage.error().contains(QStringLiteral("cancelled"), Qt::CaseInsensitive));
    auto *keep = window->findChild<QQuickItem *>("storageKeepCurrent");
    QVERIFY(keep && keep->isVisible());
    tap(keep);
    QTRY_VERIFY(!storage.pending());
    QVERIFY(window->property("continueStartup").toBool());
    QSettings reopened(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation restored(reopened, directory.filePath("data"));
    QVERIFY(!restored.pending());
    QCOMPARE(restored.dataPath(), directory.filePath("data"));
}

void StorageMigrationUiTest::disconnectedDestinationCanRetryWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    QVERIFY(QDir().mkpath(directory.filePath("destination")));
    QFile source(directory.filePath("data/item"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write("kept"), qint64(4));
    source.close();
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    QVERIFY(storage.schedule(QUrl::fromLocalFile(directory.filePath("destination")), false));
    QVERIFY(QDir(directory.path()).rename("destination", "disconnected"));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
    engine.load(QUrl::fromLocalFile(QStringLiteral(STORAGE_MIGRATION_QML)));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *copy = window->findChild<QQuickItem *>("storageCopyButton");
    QVERIFY(copy && copy->isVisible());
    tap(copy);
    QVERIFY(storage.pending());
    QVERIFY(storage.error().contains(QStringLiteral("unavailable"), Qt::CaseInsensitive));
    auto *error = window->findChild<QQuickItem *>("storageMigrationError");
    QVERIFY(error && error->isVisible());
    auto *accessible = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::AlertMessage);
    QCOMPARE(accessible->text(QAccessible::Name), storage.error());
    QVERIFY(QFile::exists(directory.filePath("data/item")));
    QVERIFY(QDir(directory.path()).rename("disconnected", "destination"));
    tap(copy);
    QTRY_VERIFY(!storage.pending());
    QVERIFY(storage.error().isEmpty());
    QVERIFY(!error->isVisible());
    QVERIFY(window->property("continueStartup").toBool());
    QVERIFY(QFile::exists(storage.dataPath() + "/item"));
    QVERIFY(QFile::exists(directory.filePath("data/item")));
}

void StorageMigrationUiTest::disconnectedActiveLocationCanRetryWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    QVERIFY(QDir().mkpath(directory.filePath("destination")));
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    QVERIFY(storage.schedule(QUrl::fromLocalFile(directory.filePath("destination")), false));
    QVERIFY(storage.migrate());
    const auto selected = storage.dataPath();
    QVERIFY(QDir(directory.path()).rename("destination", "disconnected"));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
    engine.load(QUrl::fromLocalFile(QStringLiteral(STORAGE_MIGRATION_QML)));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    auto *retry = window->findChild<QQuickItem *>("storageKeepCurrent");
    QVERIFY(retry && retry->isVisible());
    const auto tap = [&] {
        const auto point = retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap();
    QVERIFY(!window->property("continueStartup").toBool());
    auto *error = window->findChild<QQuickItem *>("storageMigrationError");
    QVERIFY(error && error->isVisible());
    QVERIFY(storage.error().contains(QStringLiteral("still unavailable")));
    QVERIFY(QDir(directory.path()).rename("disconnected", "destination"));
    tap();
    QTRY_VERIFY(window->property("continueStartup").toBool());
    QVERIFY(storage.error().isEmpty());
    QCOMPARE(storage.dataPath(), selected);
}

void StorageMigrationUiTest::insufficientSpaceCanRetryWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    QVERIFY(QDir().mkpath(directory.filePath("destination")));
    const auto available = QStorageInfo(directory.filePath("destination")).bytesAvailable();
    // Leave room for concurrent filesystem activity between the two statfs
    // calls. A one-byte margin can disappear and turn this into a huge copy.
    constexpr qint64 margin = qint64(4) * 1024 * 1024 * 1024;
    QVERIFY(available >= 0 && available < std::numeric_limits<qint64>::max() - margin);
    QFile source(directory.filePath("data/large"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.resize(available + margin));
    source.close();
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    QVERIFY(storage.schedule(QUrl::fromLocalFile(directory.filePath("destination")), false));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
    engine.load(QUrl::fromLocalFile(QStringLiteral(STORAGE_MIGRATION_QML)));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *copy = window->findChild<QQuickItem *>("storageCopyButton");
    QVERIFY(copy && copy->isVisible());
    tap(copy);
    QVERIFY(storage.pending());
    QVERIFY(storage.error().contains(QStringLiteral("insufficient space"), Qt::CaseInsensitive));
    QVERIFY(source.exists());
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.resize(16));
    source.close();
    tap(copy);
    QTRY_VERIFY(!storage.pending());
    QVERIFY(window->property("continueStartup").toBool());
    QCOMPARE(QFileInfo(storage.dataPath() + "/large").size(), qint64(16));
}

QTEST_MAIN(StorageMigrationUiTest)
#include "StorageMigrationUiTest.moc"
