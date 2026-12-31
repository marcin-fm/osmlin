#include "desktop/DesktopActivation.h"

#include <QCryptographicHash>
#include <QLocalSocket>
#include <QScopeGuard>
#include <QtTest>

class ActivationLifetimeTest : public QObject
{
    Q_OBJECT
private slots:
    void forwardedSecondaryCannotInspect()
    {
        const auto root = qEnvironmentVariable("OSMLIN_ACTIVATION_SECONDARY_ROOT");
        if (!root.isEmpty()) {
            DesktopActivation secondary(root);
            QCOMPARE(secondary.startForSetup(true, true, {"synthetic"}, {}, "token"),
                     DesktopActivation::StartResult::Forwarded);
            QCOMPARE(secondary.inspectOwnedSetup(), SetupInventory::Unavailable);
            return;
        }
        QTemporaryDir config;
        QVERIFY(config.isValid());
        DesktopActivation owner(config.path());
        QCOMPARE(owner.start(true, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
        QObject context;
        int calls = 0;
        owner.setReady(&context, [&](const QStringList &args, const QStringList &actions, const QByteArray &token) {
            ++calls;
            return args == QStringList{"synthetic"} && actions.isEmpty() && token == "token";
        });
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("OSMLIN_ACTIVATION_SECONDARY_ROOT", config.path());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"forwardedSecondaryCannotInspect"});
        QVERIFY(child.waitForStarted());
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 10000);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
        QCOMPARE(calls, 1);
        QVERIFY(owner.m_lock.isLocked());
    }

    void failedOwnerCannotInspect()
    {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        DesktopActivation activation(config.path());
        QVERIFY(activation.m_server.listen(config.filePath(QStringLiteral("already-listening"))));
        QCOMPARE(activation.startForSetup(true, false, {}, {}, {}), DesktopActivation::StartResult::Failed);
        QVERIFY(activation.m_lock.isLocked());
        QCOMPARE(activation.inspectOwnedSetup(), SetupInventory::Unavailable);
        QCOMPARE(activation.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Failed);
        activation.release();
        QCOMPARE(activation.inspectOwnedSetup(), SetupInventory::Unavailable);
        QCOMPARE(activation.start(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        activation.release();
    }

    void ownedInventoryIsAdvisory()
    {
        for (const bool graphical : {false, true}) {
            QTemporaryDir config;
            QVERIFY(config.isValid());
            DesktopActivation owner(config.path());
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
            QCOMPARE(owner.startForSetup(graphical, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            QCOMPARE(owner.startForSetup(graphical, false, {}, {}, {}), DesktopActivation::StartResult::Failed);
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Empty);
            DesktopActivation competitor(config.path());
            QCOMPARE(competitor.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Failed);
            QCOMPARE(competitor.inspectOwnedSetup(), SetupInventory::Unavailable);
            const auto sentinel = config.filePath(QStringLiteral("unknown"));
            QFile file(sentinel);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("sentinel"), qint64(8));
            file.close();
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Review);
            QVERIFY(file.remove());
            for (const auto &name : {QStringLiteral("osmlin.conf"), QStringLiteral("settings-v1.ini"),
                                      QStringLiteral("unknown-generation.ini")}) {
                QFile existing(config.filePath(name));
                QVERIFY(existing.open(QIODevice::WriteOnly));
                QCOMPARE(existing.write("keep"), qint64(4));
                existing.close();
                QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Review);
                QVERIFY(existing.remove());
            }
            const auto lock = config.filePath(QStringLiteral("storage.lock"));
            const auto saved = config.filePath(QStringLiteral("saved-lock"));
            QVERIFY(QFile::rename(lock, saved));
            const auto restoreLock = qScopeGuard([&] {
                if (QFile::exists(saved)) {
                    QFile::remove(lock);
                    QFile::rename(saved, lock);
                }
            });
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
            QFile replacement(lock);
            QVERIFY(replacement.open(QIODevice::WriteOnly));
            QCOMPARE(replacement.write("keep"), qint64(4));
            replacement.close();
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
            QVERIFY(replacement.open(QIODevice::ReadOnly));
            QCOMPARE(replacement.readAll(), QByteArray("keep"));
            replacement.close();
            QVERIFY(replacement.remove());
            QVERIFY(QFile::rename(saved, lock)); // Restore before QLockFile teardown.
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Empty);
            const auto movedRoot = config.path() + QStringLiteral("-saved");
            QVERIFY(QDir().rename(config.path(), movedRoot));
            const auto restoreRoot = qScopeGuard([&] {
                if (QFileInfo::exists(movedRoot)) {
                    QFile::rename(config.filePath(QStringLiteral("storage.lock")),
                                  movedRoot + QStringLiteral("/storage.lock"));
                    QDir().rmdir(config.path());
                    QDir().rename(movedRoot, config.path());
                }
            });
            QVERIFY(QDir().mkdir(config.path()));
            QVERIFY(QFile::rename(movedRoot + QStringLiteral("/storage.lock"), lock));
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
            QVERIFY(QFile::rename(lock, movedRoot + QStringLiteral("/storage.lock")));
            QVERIFY(QDir().rmdir(config.path()));
            QVERIFY(QDir().rename(movedRoot, config.path()));
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Empty);
            owner.release();
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Unavailable);
            QCOMPARE(owner.startForSetup(graphical, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            QCOMPARE(owner.inspectOwnedSetup(), SetupInventory::Empty);
            owner.release();
        }
    }

    void disconnectsPartialRequestBeforeUnlock()
    {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        DesktopActivation activation(config.path());
        QCOMPARE(activation.start(true, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const auto endpoint = QStringLiteral("osmlin-") + QString::fromLatin1(
            QCryptographicHash::hash(QFileInfo(config.path()).canonicalFilePath().toUtf8(),
                                     QCryptographicHash::Sha256).toHex());
        const QByteArray payload = R"([[],[],"token"])";
        int calls = 0;
        QLocalSocket pending;
        {
            QObject context;
            activation.setReady(&context, [&](const QStringList &, const QStringList &, const QByteArray &token) {
                ++calls;
                return token == "token";
            });
            QLocalSocket complete;
            complete.connectToServer(endpoint);
            QVERIFY(complete.waitForConnected());
            QCOMPARE(complete.write(payload + '\n'), payload.size() + 1);
            QTRY_VERIFY(complete.canReadLine());
            QCOMPARE(complete.readLine(), "ok\n");
            QCOMPARE(calls, 1);

            pending.connectToServer(endpoint);
            QVERIFY(pending.waitForConnected());
            QCOMPARE(pending.write(payload), payload.size());
            const auto buffered = [&] {
                for (auto *client : context.findChildren<QLocalSocket *>())
                    if (client->peek(payload.size()) == payload)
                        return true;
                return false;
            };
            QTRY_VERIFY(buffered());
            QCOMPARE(calls, 1);
        }
        QTRY_COMPARE(pending.state(), QLocalSocket::UnconnectedState);
        QCOMPARE(calls, 1);
        QLockFile lock(config.filePath(QStringLiteral("storage.lock")));
        QVERIFY(!lock.tryLock());
        QCOMPARE(lock.error(), QLockFile::LockFailedError);
        activation.release();
        QVERIFY(lock.tryLock());
    }
};

QTEST_GUILESS_MAIN(ActivationLifetimeTest)
#include "ActivationLifetimeTest.moc"
