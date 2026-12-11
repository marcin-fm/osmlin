#include "marine/AisReceiver.h"
#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QByteArray positionSentence()
{
    QByteArray sentence("!AIVDM,1,1,,A,15Muq?P0000G?t@E>4p@0?wT0<0u,0");
    unsigned char checksum = 0;
    for (qsizetype i = 1; i < sentence.size(); ++i)
        checksum ^= sentence.at(i);
    return sentence + '*' + QByteArray::number(checksum, 16).rightJustified(2, '0') + "\r\n";
}
}

class AisReceiverTest : public QObject {
    Q_OBJECT
private slots:
    void invalidUdpAddress()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
        AisReceiver receiver(settings);
        receiver.setHost(QStringLiteral("invalid address"));
        receiver.setEnabled(true);
        QVERIFY(receiver.status().startsWith(QStringLiteral("Cannot bind UDP address:")));
        receiver.setEnabled(false);
    }

    void recoversReceptionAfterInvalidUdpAddress()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, quint16(0)));
        const auto port = reservation.localPort();
        AisReceiver receiver(settings);
        receiver.setPort(port);
        receiver.setHost(QStringLiteral("invalid address"));
        receiver.setEnabled(true);
        QVERIFY(receiver.status().startsWith(QStringLiteral("Cannot bind UDP address:")));
        reservation.close();
        receiver.setHost(QStringLiteral("127.0.0.1"));
        QVERIFY(receiver.enabled());
        QCOMPARE(receiver.status(), QStringLiteral("Listening"));
        QUdpSocket sender;
        const auto sentence = positionSentence();
        QVERIFY(sender.writeDatagram(sentence, QHostAddress::LocalHost, port) > 0);
        QTRY_COMPARE(receiver.targets().size(), 1);
        receiver.setEnabled(false);
        QCOMPARE(receiver.status(), QStringLiteral("Disconnected"));
        QVERIFY(receiver.targets().isEmpty());
    }

    void udpAndExpiry() {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
        AisReceiver receiver(settings);
        QVERIFY(!receiver.enabled());
        QUdpSocket reservation;
        QVERIFY(reservation.bind(QHostAddress::LocalHost, quint16(0)));
        const auto port = reservation.localPort();
        reservation.close();
        receiver.setHost(QStringLiteral("127.0.0.1"));
        receiver.setPort(port);
        receiver.setEnabled(true);
        QCOMPARE(receiver.status(), QStringLiteral("Listening"));
        QUdpSocket sender;
        const auto sentence = positionSentence();
        QVERIFY(sender.writeDatagram(sentence, QHostAddress::LocalHost, port) > 0);
        QTRY_COMPARE(receiver.targets().size(), 1);
        receiver.ingest(sentence.trimmed(), 1000);
        QCOMPARE(receiver.targets().size(), 1);
        QCOMPARE(receiver.mapTargets().size(), 1);
        const auto target = receiver.mapTargets().first();
        QVERIFY(target.details.value(QStringLiteral("mmsi")).toUInt() > 0);
        QVERIFY(target.location.x() >= -180 && target.location.x() <= 180);
        QVERIFY(target.location.y() >= -90 && target.location.y() <= 90);
        receiver.expire(1000 + 7 * 60 * 1000);
        QCOMPARE(receiver.targets().size(), 0);
        QVERIFY(receiver.mapTargets().isEmpty());
        receiver.setEnabled(false);
        AisReceiver reopened(settings);
        QVERIFY(!reopened.enabled());
        QCOMPARE(reopened.host(), QStringLiteral("127.0.0.1"));
        QCOMPARE(reopened.port(), int(port));
    }

    void tcpFraming()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));

        AisReceiver receiver(settings);
        receiver.setProtocol(QStringLiteral("TCP"));
        receiver.setHost(QStringLiteral("127.0.0.1"));
        receiver.setPort(server.serverPort());
        receiver.setEnabled(true);
        QTRY_VERIFY(server.hasPendingConnections());
        auto *client = server.nextPendingConnection();
        const auto sentence = positionSentence();

        QSignalSpy changes(&receiver, &AisReceiver::targetsChanged);
        const QByteArray oversized(9000, 'x');
        QCOMPARE(client->write(oversized), oversized.size());
        // A genuine sentence following junk on the same line is still malformed.
        QCOMPARE(client->write(sentence), sentence.size());
        QCOMPARE(client->write(sentence.left(8)), 8);
        QCOMPARE(client->write(sentence.mid(8)), sentence.size() - 8);
        QTRY_COMPARE(changes.size(), 1);
        QCOMPARE(receiver.targets().size(), 1);
        receiver.setEnabled(false);
        QVERIFY(receiver.targets().isEmpty());
    }

    void tcpRetryReportsConnecting()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const auto port = server.serverPort();
        AisReceiver receiver(settings);
        receiver.setProtocol(QStringLiteral("TCP"));
        receiver.setHost(QStringLiteral("127.0.0.1"));
        receiver.setPort(port);
        receiver.setEnabled(true);
        QTRY_VERIFY(server.hasPendingConnections());
        auto *client = server.nextPendingConnection();
        QTRY_COMPARE(receiver.status(), QStringLiteral("Connected"));
        server.close();
        client->disconnectFromHost();
        QTRY_VERIFY(receiver.status() != QStringLiteral("Connected"));
        int connectingNotifications = 0;
        connect(&receiver, &AisReceiver::changed, &receiver, [&] {
            if (receiver.status() == QStringLiteral("Connecting"))
                ++connectingNotifications;
        });
        QTRY_VERIFY_WITH_TIMEOUT(connectingNotifications > 0, 8000);
        QVERIFY(server.listen(QHostAddress::LocalHost, port));
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 8000);
        QTRY_COMPARE(receiver.status(), QStringLiteral("Connected"));
        receiver.setEnabled(false);
        QCOMPARE(receiver.status(), QStringLiteral("Disconnected"));
    }
};
QTEST_GUILESS_MAIN(AisReceiverTest)
#include "AisReceiverTest.moc"
