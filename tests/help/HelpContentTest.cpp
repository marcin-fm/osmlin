#include "help/HelpContent.h"

#include <QSignalSpy>
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

class HelpContentTest : public QObject
{
    Q_OBJECT
private slots:
    void safeReader();
    void indexCacheAndFailure();
    void cachedArticle();
    void cachedArticleSurvivesRejectedProxyRefresh();
    void sectionsAndMedia();
};

void HelpContentTest::safeReader()
{
    const QUrl base(QStringLiteral("https://osmand.net/docs/user/map/"));
    const auto html = HelpContent::safeArticle(
        R"HTML(<html><article><h1>Map</h1><p>Hello <a href="../tracks/">tracks</a>
        <a href="javascript:alert(1)">bad</a><script>danger</script>
        <img src="file:///etc/passwd"></p></article></html>)HTML", base);
    QVERIFY(html.contains(QStringLiteral("Map")));
    QVERIFY(html.contains(QStringLiteral("https://osmand.net/docs/user/tracks/")));
    QVERIFY(!html.contains(QStringLiteral("javascript:")));
    QVERIFY(!html.contains(QStringLiteral("danger")));
    QVERIFY(!html.contains(QStringLiteral("file:")));
    QVERIFY(HelpContent::safeArticle("not an article", base).isEmpty());
    QCOMPARE(HelpContent::linkKind(base, QStringLiteral("../tracks")), QStringLiteral("article"));
    QCOMPARE(HelpContent::linkKind(base, QStringLiteral("https://example.org/")), QStringLiteral("external"));
    QCOMPARE(HelpContent::linkKind(base, QStringLiteral("file:///etc/passwd")), QStringLiteral("blocked"));
    QCOMPARE(HelpContent::linkKind(base, QStringLiteral("https://osmand.net@evil.test/")), QStringLiteral("blocked"));
}

void HelpContentTest::sectionsAndMedia()
{
    const QUrl base(QStringLiteral("https://osmand.net/docs/user/map/"));
    const auto html = HelpContent::safeArticle(
        R"HTML(<article><h2 id="overview">Overview</h2><p>Text <img src="../map.png" alt="Map image"></p><a href="#overview">Back</a><img src="file:///etc/passwd"></article>)HTML", base);
    QVERIFY(html.contains(QStringLiteral("https://osmand.net/docs/user/map.png")));
    QVERIFY(!html.contains(QStringLiteral("file:")));
    QVERIFY(HelpContent::anchorPosition(html, QStringLiteral("overview")) >= 0);
    QCOMPARE(HelpContent::anchorPosition(html, QStringLiteral("missing")), -1);
    QCOMPARE(HelpContent::linkKind(base, QStringLiteral("../map.png")), QStringLiteral("external"));
}

void HelpContentTest::cachedArticle()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString key = QStringLiteral("https://osmand.net/docs/user/map/");
    const QString name = QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
    QFile file(directory.filePath(name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("<article><h1>Cached map</h1><p>Offline text</p></article>");
    file.close();
    HelpContent content(directory.path());
    QSignalSpy spy(&content, &HelpContent::articleReady);
    content.loadArticle(QUrl(QStringLiteral("https://osmand.net/docs/user/map")));
    QCOMPARE(spy.size(), 1);
    QVERIFY(spy.at(0).at(1).toString().contains(QStringLiteral("Offline text")));
    QVERIFY(spy.at(0).at(2).toBool());
    content.cancel();
    QCOMPARE(spy.size(), 1);
    content.loadArticle(QUrl(QStringLiteral("file:///etc/passwd")));
    QCOMPARE(spy.size(), 2);
    QVERIFY(!spy.at(1).at(3).toString().isEmpty());
}

void HelpContentTest::cachedArticleSurvivesRejectedProxyRefresh()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString key = QStringLiteral("https://osmand.net/docs/user/map/");
    const QString name = QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
    const QByteArray cachedBytes = "<article><h1>Cached map</h1><p>Offline text</p></article>";
    QFile file(directory.filePath(name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(cachedBytes), qint64(cachedBytes.size()));
    file.close();

    QTcpServer proxy;
    QVERIFY(proxy.listen(QHostAddress::LocalHost));
    QByteArray connectRequest;
    bool rejected = false;
    connect(&proxy, &QTcpServer::newConnection, &proxy, [&] {
        auto *socket = proxy.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            connectRequest += socket->readAll();
            const auto headerEnd = connectRequest.indexOf("\r\n\r\n");
            if (headerEnd < 0 || rejected)
                return;
            rejected = true;
            socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
    });

    HelpContent content(directory.path());
    auto *network = content.findChild<QNetworkAccessManager *>();
    QVERIFY(network);
    network->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"),
                                    proxy.serverPort()));
    QSignalSpy spy(&content, &HelpContent::articleReady);

    content.loadArticle(QUrl(QStringLiteral("https://osmand.net/docs/user/map")));
    QCOMPARE(spy.size(), 1);
    QVERIFY(spy.at(0).at(1).toString().contains(QStringLiteral("Offline text")));
    QVERIFY(spy.at(0).at(2).toBool());

    QTRY_VERIFY_WITH_TIMEOUT(rejected, 5000);
    QVERIFY(connectRequest.startsWith("CONNECT osmand.net:443 HTTP/1.1\r\n"));
    QVERIFY(connectRequest.endsWith("\r\n\r\n"));
    QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 2, 5000);
    QVERIFY(spy.at(1).at(1).toString().isEmpty());
    QVERIFY(!spy.at(1).at(2).toBool());
    QVERIFY(!spy.at(1).at(3).toString().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), cachedBytes);
    file.close();
    content.cancel();
}

void HelpContentTest::indexCacheAndFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    connect(&server, &QTcpServer::newConnection, &server, [&server] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
            socket->readAll();
            const QByteArray body = R"({"articles":[{"level":2,"label":"Map","url":"/docs/user/map"}]})";
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    HelpContent content(directory.path(), nullptr, url);
    QSignalSpy spy(&content, &HelpContent::indexReady);
    content.loadIndex();
    QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 1, 5000);
    QCOMPARE(spy.at(0).at(1).toBool(), false);
    const auto downloaded = spy.at(0).at(0).toString();
    QVERIFY(downloaded.contains(QStringLiteral("Map")));
    server.close();
    spy.clear();
    content.loadIndex();
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.at(0).at(1).toBool(), true);
    QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 2, 5000);
    QVERIFY(!spy.at(1).at(2).toString().isEmpty());

    HelpContent reopened(directory.path(), nullptr, url);
    QSignalSpy restored(&reopened, &HelpContent::indexReady);
    reopened.loadIndex();
    QCOMPARE(restored.size(), 1);
    QCOMPARE(restored.first().at(0).toString(), downloaded);
    QVERIFY(restored.first().at(1).toBool());
    reopened.cancel();
}

QTEST_MAIN(HelpContentTest)
#include "HelpContentTest.moc"
