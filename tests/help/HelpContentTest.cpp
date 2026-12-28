#include "help/HelpContent.h"

#include <QSignalSpy>
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QByteArray indexBytes = R"({"articles":[{"level":2,"label":"Map","url":"/docs/user/map"}]})";
const QByteArray articleKey = "https://osmand.net/docs/user/map/";

bool seedCache(const QTemporaryDir &directory, const QByteArray &key, const QByteArray &bytes)
{
    const auto name = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
    QFile file(directory.filePath(QString::fromLatin1(name)));
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}
}

class HelpContentTest : public QObject
{
    Q_OBJECT
private slots:
    void safeReader();
    void indexCacheAndFailure();
    void cachedArticle();
    void cachedArticleSurvivesRejectedProxyRefresh();
    void sectionsAndMedia();
    void cancelFromCachedArticleStopsRefresh();
    void nestedIndexLoadOwnsRefresh();
    void destroyingReaderDuringCachedDelivery();
    void destroyingReaderDuringFinalDelivery();
    void cancellationSuppressesCompletedReply();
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

void HelpContentTest::cancelFromCachedArticleStopsRefresh()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(seedCache(directory, articleKey, "<article><p>Saved</p></article>"));
    HelpContent content(directory.path());
    auto *network = content.findChild<QNetworkAccessManager *>();
    QVERIFY(network);
    QSignalSpy article(&content, &HelpContent::articleReady);
    connect(&content, &HelpContent::articleReady, &content, &HelpContent::cancel);
    content.loadArticle(QUrl(QString::fromLatin1(articleKey)));
    QCOMPARE(article.size(), 1);
    QVERIFY(article.first().at(2).toBool());
    QVERIFY(article.first().at(1).toString().contains(QStringLiteral("Saved")));
    QVERIFY(network->findChildren<QNetworkReply *>().isEmpty());
}

void HelpContentTest::nestedIndexLoadOwnsRefresh()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(seedCache(directory, "index", indexBytes));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    HelpContent content(directory.path(), nullptr, url);
    QSignalSpy index(&content, &HelpContent::indexReady);
    QPointer<QNetworkReply> nested;
    connect(&content, &HelpContent::indexReady, this, [&] {
        if (index.size() == 1) {
            content.loadIndex();
            nested = content.findChild<QNetworkReply *>();
        }
    });
    content.loadIndex();
    QCOMPARE(index.size(), 2);
    QVERIFY(index.at(0).at(1).toBool());
    QVERIFY(index.at(1).at(1).toBool());
    QVERIFY(nested);
    QCOMPARE(content.findChildren<QNetworkReply *>().size(), 1);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QVERIFY(socket);
    QTRY_VERIFY(socket->bytesAvailable());
    socket->write("HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_COMPARE(index.size(), 3);
    QVERIFY(!index.last().at(1).toBool());
    QVERIFY(!index.last().at(2).toString().isEmpty());
    QTRY_VERIFY(!nested);
    QCOMPARE(index.size(), 3);
}

void HelpContentTest::destroyingReaderDuringCachedDelivery()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(seedCache(directory, "index", indexBytes));
    QPointer<HelpContent> reader = new HelpContent(directory.path(), this);
    QSignalSpy index(reader, &HelpContent::indexReady);
    connect(reader, &HelpContent::indexReady, this, [&] { delete reader.data(); });
    reader->loadIndex();
    QVERIFY(!reader);
    QCOMPARE(index.size(), 1);
    QVERIFY(index.first().at(1).toBool());
}

void HelpContentTest::destroyingReaderDuringFinalDelivery()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QUrl url(QStringLiteral("data:text/plain,untrusted"));
    QPointer<HelpContent> reader = new HelpContent(directory.path(), this, url);
    QSignalSpy index(reader, &HelpContent::indexReady);
    connect(reader, &HelpContent::indexReady, this, [&] { delete reader.data(); });
    reader->loadIndex();
    QTRY_VERIFY(!reader);
    QCOMPARE(index.size(), 1);
    QVERIFY(!index.first().at(1).toBool());
    QVERIFY(!index.first().at(2).toString().isEmpty());
}

void HelpContentTest::cancellationSuppressesCompletedReply()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HelpContent content(directory.path(), nullptr, QUrl(QStringLiteral("data:text/plain,untrusted")));
    QSignalSpy index(&content, &HelpContent::indexReady);
    content.loadIndex();
    QPointer<QNetworkReply> reply = content.findChild<QNetworkReply *>();
    QVERIFY(reply);
    bool cancelled = false;
    connect(reply, &QNetworkReply::finished, &content, [&] {
        cancelled = true;
        content.cancel();
    });
    QTRY_VERIFY(!reply);
    QVERIFY(cancelled);
    QVERIFY(index.isEmpty());
}

QTEST_MAIN(HelpContentTest)
#include "HelpContentTest.moc"
