#include "desktop/DesktopActivation.h"

#include <QCryptographicHash>
#include <QLocalSocket>
#include <QtTest>

class ActivationLifetimeTest : public QObject
{
    Q_OBJECT
private slots:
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
