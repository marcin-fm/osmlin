#include "desktop/DesktopActivation.h"

#include <QCryptographicHash>
#include <QLocalSocket>
#include <QtTest>

class ActivationLifetimeTest : public QObject
{
    Q_OBJECT
    static QString endpointFor(const QTemporaryDir &config)
    {
        return QStringLiteral("osmlin-") + QString::fromLatin1(
            QCryptographicHash::hash(QFileInfo(config.path()).canonicalFilePath().toUtf8(),
                                     QCryptographicHash::Sha256).toHex());
    }

private slots:
    void forwardsPendingRequestsOnce()
    {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        DesktopActivation activation(config.path());
        QCOMPARE(activation.start(true, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const auto endpoint = endpointFor(config);
        QLocalSocket abandoned, first, second;
        for (auto *sender : {&abandoned, &first, &second}) {
            sender->connectToServer(endpoint);
            QVERIFY(sender->waitForConnected(2000));
        }
        const QByteArray stale = "[[],[],\"stale\"]\n";
        const QByteArray request = "[[],[\"search\"],\"first\"]\n";
        const QByteArray other = "[[],[\"search\"],\"second\"]\n";
        QCOMPARE(abandoned.write(stale), stale.size());
        QCOMPARE(first.write(request + request), 2 * request.size());
        QCOMPARE(second.write(other), other.size());
        // Let the server receive the lines before the application installs its handler.
        QTRY_VERIFY(!abandoned.bytesToWrite() && !first.bytesToWrite() && !second.bytesToWrite());
        QTest::qWait(100);
        abandoned.abort();

        QList<QByteArray> delivered;
        QObject context;
        activation.setReady(&context, [&](const QStringList &args, const QStringList &actions,
                                          const QByteArray &token) {
            delivered.append(token);
            return args.isEmpty() && actions == QStringList{"search"} && token == "first";
        });
        QTRY_COMPARE(first.state(), QLocalSocket::UnconnectedState);
        QTRY_COMPARE(second.state(), QLocalSocket::UnconnectedState);
        QCOMPARE(first.readAll(), "ok\n");
        QCOMPARE(second.readAll(), "error\n");
        QCOMPARE(delivered, (QList<QByteArray>{"first", "second"}));
    }

    void disconnectsPartialRequestBeforeUnlock()
    {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        DesktopActivation activation(config.path());
        QCOMPARE(activation.start(true, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const auto endpoint = endpointFor(config);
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
