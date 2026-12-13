#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QAccessible>
#include <QCryptographicHash>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QProcess>
#include <QQuickWindow>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <functional>
#include <limits>
#include <zlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace MapViewTestSupport;

namespace {
bool compositorTap(const QPoint &position, qreal scale)
{
    const auto path = qgetenv("XDG_RUNTIME_DIR") + "/osmlin-touch.sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= int(sizeof(address.sun_path)))
        return false;
    memcpy(address.sun_path, path.constData(), path.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    const auto message = QByteArray::number(qRound(position.x() * scale)) + ' '
        + QByteArray::number(qRound(position.y() * scale));
    const bool ok = sendto(fd, message.constData(), message.size(), 0,
                           reinterpret_cast<sockaddr *>(&address), sizeof(address)) == message.size();
    close(fd);
    return ok;
}

class CloudServer : public QTcpServer
{
public:
    struct Request {
        QByteArray method;
        QString path;
        QUrlQuery fields;
        QByteArray contentType;
        QByteArray body;
    };

    struct Response {
        QByteArray status;
        QByteArray body;
        bool truncated = false;
        std::function<void()> beforeSend = {};
    };

    CloudServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, bytes = QByteArray()]() mutable {
                    bytes += socket->readAll();
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const auto headers = bytes.left(end).split('\n');
                    qsizetype size = 0;
                    QByteArray contentType;
                    for (const auto &header : headers) {
                        if (header.toLower().startsWith("content-length:"))
                            size = header.mid(15).trimmed().toLongLong();
                        if (header.toLower().startsWith("content-type:"))
                            contentType = header.mid(13).trimmed();
                    }
                    if (bytes.size() < end + 4 + size)
                        return;
                    const auto firstLine = headers.first().split(' ');
                    const auto url = QUrl::fromEncoded(firstLine.value(1));
                    const auto method = firstLine.value(0);
                    const auto payload = bytes.mid(end + 4, size);
                    const auto fields = contentType.startsWith("application/x-www-form-urlencoded")
                        ? QUrlQuery(QString::fromLatin1(payload)) : QUrlQuery(url);
                    requests.append({method, url.path(), fields, contentType, payload});
                    const auto [status, body, truncated, beforeSend] =
                        results.value(requests.size() - 1, {"500 Unexpected", "{}"});
                    if (beforeSend)
                        beforeSend();
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\n"
                                  "Connection: close\r\nContent-Length: " + QByteArray::number(body.size() + (truncated || requests.size() == truncatedResponse ? 10 : 0))
                                  + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/userdata/").arg(serverPort()));
    }

    QList<Request> requests;
    QList<Response> results;
    qsizetype truncatedResponse = 0;
};

const QByteArray cloudInventory = R"({"allFiles":[
    {"type":"GPX","name":"Trips/River.gpx","filesize":400,"zipSize":123,"clienttimems":"1785339500000","updatetimems":1785339600000},
    {"type":"GPX","name":"Trips/River.gpx","filesize":-1,"zipSize":-1,"clienttimems":1.5,"updatetimems":1785339600010},
    {"type":"GPX","name":"Trips/River.gpx.info","filesize":"14","zipSize":"invalid","clienttimems":"invalid","updatetimems":"1785339600003"}
]})";

QByteArray uploadedData(const CloudServer::Request &request, const QByteArray &filename)
{
    const auto boundary = request.contentType.indexOf("boundary=");
    if (!request.contentType.startsWith("multipart/form-data;") || boundary < 0)
        return {};
    auto delim = request.contentType.mid(boundary + 9);
    if (delim.startsWith('"') && delim.endsWith('"'))
        delim = delim.mid(1, delim.size() - 2);
    const auto end = request.body.indexOf("\r\n\r\n");
    const auto headers = request.body.left(end);
    const auto trailer = "\r\n--" + delim + "--\r\n";
    if (end < 0 || !headers.startsWith("--" + delim + "\r\n")
        || !headers.contains("form-data; name=\"file\"; filename=\"" + filename + ".gz\"")
        || !headers.toLower().contains("content-type: application/octet-stream")
        || !request.body.endsWith(trailer))
        return {};

    auto gzip = request.body.mid(end + 4).chopped(trailer.size());
    QByteArray plain(64 * 1024, '\0');
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(gzip.data());
    stream.avail_in = static_cast<uInt>(gzip.size());
    stream.next_out = reinterpret_cast<Bytef *>(plain.data());
    stream.avail_out = static_cast<uInt>(plain.size());
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return {};
    const auto status = inflate(&stream, Z_FINISH);
    const auto size = stream.total_out;
    const bool complete = status == Z_STREAM_END && stream.avail_in == 0;
    inflateEnd(&stream);
    return complete ? plain.left(size) : QByteArray{};
}
}

void MapViewTest::revokesCloudConflictConsentOnDisable_data()
{
    QTest::addColumn<bool>("category");
    QTest::newRow("category") << true;
    QTest::newRow("automatic sync") << false;
}

void MapViewTest::revokesCloudConflictConsentOnDisable()
{
    QFETCH(bool, category);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    CloudBackup cloud(prefs, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory},
        {"200 OK", inventory},
        {"200 OK", inventory, false, [&] {
             if (category) {
                 cloud.setSyncCategoryEnabled("FAVOURITES", false);
                 cloud.setSyncCategoryEnabled("FAVOURITES", true);
             } else {
                 cloud.setAutoSync(false);
                 cloud.setAutoSync(true);
             }
         }},
        {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(!cloud.conflict().isEmpty());
    QVERIFY(cloud.error().contains("conflict"));
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 7);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
}

void MapViewTest::retainsCloudConflictAfterUploadBegins()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    CloudBackup cloud(prefs, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1237})", false, [&] {
             cloud.setAutoSync(false);
             cloud.setAutoSync(true);
         }},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
}

void MapViewTest::rejectsMalformedCloudRegistrationError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token","error":"bad"})"},
        {"200 OK", R"({"id":"1","accesstoken":"token","error":null})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(!cloud.error().isEmpty());
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 3);
}

void MapViewTest::reportsCloudAccountServiceErrors()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":4,"message":"No order id"}})"},
        {"503 Unavailable", R"({"error":{"errorCode":6,"message":"Temporarily unavailable"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":999,"message":"Account requires administrator review"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":999,"message":"<a href='https://example.org'>click</a>"}})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().contains("subscription"));
    QVERIFY(cloud.state() != CloudBackup::SignedIn);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().contains("temporarily unavailable"));
    QVERIFY(cloud.state() != CloudBackup::SignedIn);
    for (int i = 0; i < 2; ++i) {
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud did not return the expected response."));
        QVERIFY(cloud.state() != CloudBackup::SignedIn);
    }
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::reportsCloudSubscriptionAccountWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"Subscription: user was already signed up as owner@example.org"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"user was already signed up as <b>owner@example.org</b>"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"user was already signed up as owner@example.org\nsecret"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109}})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&cloud)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        const auto position = sceneCenter(item(name));
        QVERIFY(window->contentItem()->contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("cloudEmail") && item("cloudEmail")->isVisible());
    QVERIFY(item("cloudEmail")->setProperty("text", QStringLiteral("test@example.org")));
    for (int i = 0; i < 4; ++i) {
        tap("cloudSignIn");
        QTRY_COMPARE(server.requests.size(), i + 1);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.state(), CloudBackup::SignedOut);
        auto *error = item("cloudBackupError");
        QTRY_VERIFY(error && error->isVisible());
        const auto expected = i == 0
            ? QStringLiteral("This subscription is already linked to another account: owner@example.org.")
            : QStringLiteral("This subscription is already linked to another account.");
        QCOMPARE(cloud.error(), expected);
        QCOMPARE(error->property("text").toString(), expected);
        auto *accessible = QAccessible::queryAccessibleInterface(error);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), expected);
        if (i == 0) {
            QTest::qWait(1000); // Allow the inline-message reveal animation to finish.
            saveScreenshot(window, QStringLiteral("phone-cloud-linked-account.png"));
            auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
            QVERIFY(scroll);
            const QPoint bottom = scroll->mapToScene({8, scroll->height() * 3 / 4}).toPoint();
            const QPoint top = scroll->mapToScene({8, scroll->height() / 4}).toPoint();
            const auto swipe = [&](const QPoint &from, const QPoint &to) {
                QTest::touchEvent(window, touch).press(0, from, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).move(0, (from + to) / 2, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).move(0, to, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).release(0, to, window);
                QTRY_VERIFY(!scroll->property("moving").toBool());
            };
            const bool scrollable = !scroll->property("atYEnd").toBool();
            for (int gesture = 0; gesture < 8 && !scroll->property("atYEnd").toBool(); ++gesture)
                swipe(bottom, top);
            QVERIFY(scroll->property("atYEnd").toBool());
            if (scrollable) {
                saveScreenshot(window, QStringLiteral("phone-cloud-linked-account-bottom.png"));
                for (int gesture = 0; gesture < 8 && !scroll->property("atYBeginning").toBool(); ++gesture)
                    swipe(top, bottom);
                QVERIFY(scroll->property("atYBeginning").toBool());
            }
        }
    }
    tap("cloudSignIn");
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QTRY_VERIFY(!item("cloudBackupError")->isVisible());
    QCOMPARE(server.requests.size(), 6);
}

void MapViewTest::retriesCloudDeviceRegistrationAfterOutage()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"404 Not Found", "{}"},
        {"503 Unavailable", R"({"error":{"errorCode":101}})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    for (int i = 0; i < 2; ++i) {
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.state(), CloudBackup::SignedOut);
        QVERIFY(cloud.error().contains("temporarily unavailable"));
    }
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::resendsCloudSignupCodeAsLogin()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":103}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", false);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    const auto key = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    const auto initialSent = settings.value(key).toLongLong();
    QVERIFY(initialSent > 0);
    QVERIFY(!cloud.codeResendDue());
    settings.setValue(key, QDateTime::currentMSecsSinceEpoch() + 600000);
    QVERIFY(!cloud.codeResendDue());
    const auto expired = QDateTime::currentMSecsSinceEpoch() - 600001;
    settings.setValue(key, expired);
    QVERIFY(cloud.codeResendDue());
    QCOMPARE(server.requests.at(1).fields.queryItemValue("login"), QStringLiteral("false"));
    cloud.resend();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(settings.value(key).toLongLong(), expired);
    QVERIFY(cloud.codeResendDue());
    QCOMPARE(server.requests.at(2).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.resend();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(settings.value(key).toLongLong() > expired);
    QVERIFY(!cloud.codeResendDue());
    QCOMPARE(server.requests.at(3).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.verify("123456");
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
}

void MapViewTest::resendsExpiredCloudCodeWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"status":"ok"})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin("test@example.org", true);
    QTRY_COMPARE(backup.state(), CloudBackup::CodeRequired);
    const auto key = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    settings.setValue(key, QDateTime::currentMSecsSinceEpoch() - 600001);
    settings.sync();
    QSettings reopened(directory.filePath("settings.ini"), QSettings::IniFormat);
    QCOMPARE(reopened.value(key).toLongLong(), settings.value(key).toLongLong());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&] {
        QTRY_VERIFY(item("cloudCodeMissing") && item("cloudCodeMissing")->isVisible()
                    && item("cloudCodeMissing")->isEnabled());
        const auto position = sceneCenter(item("cloudCodeMissing"));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap();
    QTRY_COMPARE(server.requests.size(), 3);
    QTRY_VERIFY(!backup.busy());
    QVERIFY(!backup.error().isEmpty());
    QVERIFY(backup.codeResendDue());
    QVERIFY(!item("cloudCodeHelp")->isVisible());
    tap();
    QTRY_COMPARE(server.requests.size(), 4);
    QTRY_VERIFY(!backup.busy());
    QVERIFY(backup.error().isEmpty());
    QVERIFY(!backup.codeResendDue());
    tap();
    QTRY_VERIFY(item("cloudCodeHelp")->isVisible());
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::rejectsAmbiguousCloudVersionInventory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray duplicate = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
        {"type":"GPX","name":"Other.gpx","filesize":10,"updatetimems":10}]})";
    const QByteArray ambiguous = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":10},
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", duplicate}, {"200 OK", ambiguous}, {"200 OK", duplicate}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 2);
    const auto trip = cloud.files().first().toMap();
    QCOMPARE(trip.value("name").toString(), QStringLiteral("Trip.gpx"));
    QVERIFY(cloud.canMoveToTrash(trip));

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    QVERIFY(!cloud.canMoveToTrash(trip));
    QVERIFY(!cloud.canRestoreFromTrash(trip));
    cloud.deleteVersion(trip);
    cloud.moveToTrash(trip);
    cloud.restoreFromTrash(trip);
    QCOMPARE(server.requests.size(), 3);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 2);
    QVERIFY(cloud.canMoveToTrash(trip));
}

void MapViewTest::retainsCloudInventoryAfterMalformedRefreshError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":123}]})"},
        {"200 OK", R"({"allFiles":[],"error":false})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto files = cloud.files();
    QCOMPARE(files.size(), 1);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(cloud.state(), CloudBackup::SignedIn);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.files().isEmpty());
}

void MapViewTest::rejectsFractionalCloudInventoryNumbers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray valid = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":"1234"}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", valid},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":-0.5,"updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":1,"updatetimems":1235.5}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":9223372036854775808,"updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":"-9223372036854775809","updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[
            {"type":"GPX","name":"DeletedNumeric.gpx","filesize":-9223372036854775808,"updatetimems":1235},
            {"type":"GPX","name":"DeletedString.gpx","filesize":"-9223372036854775808","updatetimems":1236},
            {"type":"GPX","name":"Trip.gpx","filesize":9223372036854775807,"updatetimems":1237}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":"0","updatetimems":1235}]})"},
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(cloud.files().size(), 1);
    const auto previous = cloud.files();
    QVERIFY(previous.first().toMap().value("deleted").toBool());

    for (int attempt = 0; attempt < 4; ++attempt) {
        cloud.refresh();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY(!cloud.error().isEmpty());
        QCOMPARE(cloud.files(), previous);
    }

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 3);
    const auto numericDeleted = cloud.files().at(0).toMap();
    QCOMPARE(numericDeleted.value("name").toString(), QStringLiteral("DeletedNumeric.gpx"));
    QVERIFY(numericDeleted.value("deleted").toBool());
    QCOMPARE(numericDeleted.value("size").toLongLong(), std::numeric_limits<qint64>::min());
    const auto stringDeleted = cloud.files().at(1).toMap();
    QCOMPARE(stringDeleted.value("name").toString(), QStringLiteral("DeletedString.gpx"));
    QVERIFY(stringDeleted.value("deleted").toBool());
    QCOMPARE(stringDeleted.value("size").toLongLong(), std::numeric_limits<qint64>::min());
    const auto live = cloud.files().at(2).toMap();
    QVERIFY(!live.value("deleted").toBool());
    QCOMPARE(live.value("size").toLongLong(), std::numeric_limits<qint64>::max());
    QCOMPARE(cloud.lastBackupTime(), 1237LL);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 1);
    QVERIFY(!cloud.files().first().toMap().value("deleted").toBool());
    QCOMPARE(cloud.lastBackupTime(), 1235LL);
}

void MapViewTest::schedulesCloudSyncOnResume()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    const auto active = [] {
        return QMetaObject::invokeMethod(qGuiApp, "applicationStateChanged", Qt::DirectConnection,
                                        Q_ARG(Qt::ApplicationState, Qt::ApplicationActive));
    };
    QVERIFY(active());
    QVERIFY(!cloud.m_resumeTimer.isActive());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(active());
    QVERIFY(!cloud.m_resumeTimer.isActive());
    cloud.setAutoSync(true);
    cloud.m_syncTimer.start(3600000);
    QVERIFY(active());
    QVERIFY(cloud.m_resumeTimer.remainingTime() > 19000);
    QVERIFY(cloud.m_resumeTimer.remainingTime() <= 21000);
    QVERIFY(active());
    QVERIFY(cloud.m_resumeTimer.remainingTime() <= 21000);
    // Simulate an attempt after activation, just before the callback.
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch());
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_syncTimer.remainingTime() <= 61000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch() - 120000);
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_syncTimer.remainingTime() <= 1000);
    cloud.m_syncTimer.start(3600000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch());
    cloud.m_resumeTimer.start(1);
    QTRY_VERIFY(!cloud.m_resumeTimer.isActive());
    QVERIFY(cloud.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_syncTimer.remainingTime() <= 61000);
    cloud.m_syncTimer.start(5000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", std::numeric_limits<qint64>::max());
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_syncTimer.remainingTime() <= 5250);
    cloud.m_syncTimer.start(3600000);
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_syncTimer.remainingTime() <= 61000);
    cloud.setAutoSync(false);
    QVERIFY(!cloud.m_resumeTimer.isActive());
    QVERIFY(!cloud.m_syncTimer.isActive());
    QVERIFY(active());
    QVERIFY(!cloud.m_resumeTimer.isActive());
    cloud.setAutoSync(true);
    QVERIFY(active());
    cloud.signOut();
    QVERIFY(!cloud.m_resumeTimer.isActive());
    QVERIFY(!cloud.m_syncTimer.isActive());
    QVERIFY(active());
    QVERIFY(!cloud.m_resumeTimer.isActive());
    QCOMPARE(server.requests.size(), 2);
}

void MapViewTest::retriesCloudSyncAfterInitialListFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray device = R"({"id":"1","accesstoken":"token"})";
    server.results = {
        {"200 OK", device}, {"503 Unavailable", "{}"},
        {"200 OK", device}, {"200 OK", R"({"allFiles":[{"name":"incomplete.gpx"}]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);

    cloud.begin("disabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.m_syncTimer.isActive());
    cloud.signOut();

    const auto account = QCryptographicHash::hash("enabled@example.org", QCryptographicHash::Sha256).toHex();
    settings.setValue(QStringLiteral("cloud/sync/") + QString::fromLatin1(account) + "/enabled", true);
    cloud.begin("enabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 4);

    cloud.m_syncTimer.stop();
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_syncTimer, "timeout"));
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_syncTimer.isActive());
    cloud.setAutoSync(false);
    QVERIFY(!cloud.m_syncTimer.isActive());
}

void MapViewTest::manuallyRecoversCloudSyncAfterInitialHttpFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    const auto account = QCryptographicHash::hash("enabled@example.org", QCryptographicHash::Sha256).toHex();
    settings.setValue(QStringLiteral("cloud/sync/") + QString::fromLatin1(account) + "/enabled", true);
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("enabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 2);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_syncTimer.isActive());
    cloud.signOut();
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(!cloud.m_syncTimer.isActive());
    QVERIFY(!cloud.m_resumeTimer.isActive());
    QCOMPARE(server.requests.size(), 3);
}

void MapViewTest::reportsCloudPreferenceWriteFailuresWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(path, QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible() && control->isEnabled(), name);
        revealControl(control);
        const auto position = sceneCenter(control);
        QVERIFY2(window->contentItem()->contains(position), name);
        if (qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH"))
            QVERIFY(compositorTap(position, window->devicePixelRatio()));
        else {
            QTest::touchEvent(window, touch).press(0, position, window);
            QTest::touchEvent(window, touch).release(0, position, window);
        }
    };

    const auto originalPath = path + QStringLiteral(".saved");
    QVERIFY(QFile::rename(path, originalPath));
    QVERIFY(QDir().mkdir(path));
    tap("cloudAutoSync");
    QVERIFY(!backup.autoSync());
    QTRY_VERIFY(!item("cloudAutoSync")->property("checked").toBool());
    QTRY_VERIFY(item("cloudPreferenceError")->isVisible());
    QVERIFY(backup.preferenceError().contains(QStringLiteral("automatic cloud backup")));
    tap("cloudCategoryNAVIGATION_HISTORY");
    QVERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QVERIFY(backup.preferenceError().contains(QStringLiteral("category")));
    QTest::qWait(250); // Allow the inline message to finish opening.
    saveScreenshot(window, QStringLiteral("phone-cloud-preference-write-error.png"));

    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(originalPath, path));
    tap("cloudCategoryNAVIGATION_HISTORY");
    QVERIFY(backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(backup.preferenceError().isEmpty());
    tap("cloudAutoSync");
    QVERIFY(backup.autoSync());

    QVERIFY(QFile::rename(path, originalPath));
    QVERIFY(QDir().mkdir(path));
    tap("cloudAutoSync");
    QVERIFY(!backup.autoSync());
    QTRY_VERIFY(!item("cloudAutoSync")->property("checked").toBool());
    QVERIFY(!backup.preferenceError().isEmpty());
    tap("cloudCategoryNAVIGATION_HISTORY");
    QVERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QCOMPARE(server.requests.size(), 2);
}

void MapViewTest::preservesEarlierCloudTimerAndRecoversListFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"500 Internal Server Error", R"({"error":"temporary failure"})"},
        {"200 OK", empty}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("timer@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(server.requests.size(), 2);

    cloud.setAutoSync(true);
    QVERIFY(cloud.m_syncTimer.isActive());
    const auto initialInterval = cloud.m_syncTimer.interval();
    const auto initialTimer = cloud.m_syncTimer.timerId();
    cloud.setSyncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY"), true);
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(cloud.m_syncTimer.interval(), initialInterval);
    QCOMPARE(cloud.m_syncTimer.timerId(), initialTimer);

    cloud.m_syncTimer.stop();
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_syncTimer, "timeout"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_syncTimer.isActive());
    QVERIFY(cloud.m_syncTimer.interval() > initialInterval);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
}

void MapViewTest::signsInToCloudAndListsVersions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("cloud/deviceId"), QStringLiteral("test-device"));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104,"message":"Needs verification"}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"400 Bad Request", R"({"error":{"errorCode":105,"message":"Invalid token"}})"},
        {"200 OK", R"({"id":33.5,"accesstoken":"test+token/?&"})"},
        {"200 OK", R"({"id":33,"accesstoken":"test+token/?&"})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"allFiles":[{"name":"incomplete.gpx"}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":106,"message":"File not available"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":105}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trips/River.gpx","filesize":-1,"updatetimems":1785339600010}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":103,"message":"Not registered"}})"},
        {"200 OK", R"({"status":"ok"})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("invalid"), true);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(server.requests.isEmpty());
    cloud.begin(QStringLiteral(" dev+maps@example.org "), true);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(server.requests.at(0).method, QByteArray("POST"));
    QCOMPARE(server.requests.at(0).path, QStringLiteral("/userdata/device-register"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("email", QUrl::FullyDecoded),
             QStringLiteral("dev+maps@example.org"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("deviceid"), QStringLiteral("test-device"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("token"), QString());
    QCOMPARE(server.requests.at(1).path, QStringLiteral("/userdata/user-register"));
    QCOMPARE(server.requests.at(1).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.verify(QStringLiteral("wrong"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud rejected the device ID or token."));
    cloud.verify(QStringLiteral("123456"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    cloud.verify(QStringLiteral("123456"));
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_COMPARE(cloud.files().size(), 3);
    QCOMPARE(server.requests.at(3).fields.queryItemValue("token"), QStringLiteral("123456"));
    QCOMPARE(server.requests.at(4).fields.queryItemValue("token"), QStringLiteral("123456"));
    QCOMPARE(server.requests.at(5).method, QByteArray("GET"));
    QCOMPARE(server.requests.at(5).path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("deviceid"), QStringLiteral("33"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("accessToken", QUrl::FullyDecoded),
             QStringLiteral("test+token/?&"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("allVersions"), QStringLiteral("true"));
    QVERIFY(cloud.files().at(1).toMap().value("deleted").toBool());
    QVERIFY(cloud.files().at(2).toMap().value("metadata").toBool());
    QCOMPARE(cloud.files().at(0).toMap().value("compressedSize").toLongLong(), 123LL);
    QVERIFY(!cloud.files().at(1).toMap().contains("compressedSize"));
    QVERIFY(!cloud.files().at(2).toMap().contains("compressedSize"));
    QCOMPARE(cloud.files().at(0).toMap().value("sourceModified").toLongLong(), 1785339500000LL);
    QVERIFY(!cloud.files().at(1).toMap().contains("sourceModified"));
    QVERIFY(!cloud.files().at(2).toMap().contains("sourceModified"));
    QVERIFY(!cloud.files().at(0).toMap().value("current").toBool());
    QVERIFY(cloud.files().at(1).toMap().value("current").toBool());
    QVERIFY(cloud.files().at(2).toMap().value("current").toBool());
    QCOMPARE(cloud.files().at(0).toMap().value("updated").toLongLong(), 1785339600000LL);
    QCOMPARE(cloud.lastBackupTime(), 1785339600003LL);
    const auto files = cloud.files();
    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);
    auto unknown = files.first().toMap();
    unknown.insert(QStringLiteral("updated"), 1785339600001LL);
    cloud.deleteVersion(unknown);
    QCOMPARE(server.requests.size(), 7);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud rejected the device ID or token."));
    QCOMPARE(cloud.state(), CloudBackup::SignedIn);
    QCOMPARE(cloud.files(), files);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(!cloud.result().isEmpty());
    QCOMPARE(cloud.files(), QVariantList{files.at(1)});
    const auto request = server.requests.at(9);
    QCOMPARE(request.method, QByteArray("POST"));
    QCOMPARE(request.path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(request.fields.queryItemValue("type"), QStringLiteral("GPX"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Trips/River.gpx"));
    QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QCOMPARE(request.fields.queryItemValue("accessToken", QUrl::FullyDecoded), QStringLiteral("test+token/?&"));
    cloud.signOut();
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    const auto codeSentKey = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("dev+maps@example.org"), QCryptographicHash::Sha256).toHex());
    QCOMPARE(settings.allKeys(), (QStringList{codeSentKey, QStringLiteral("cloud/deviceId")}));
    QVERIFY(settings.value(codeSentKey).toLongLong() > 0);
    QCOMPARE(settings.value(QStringLiteral("cloud/deviceId")).toString(), QStringLiteral("test-device"));
    cloud.begin(QStringLiteral("new@example.org"), false);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(server.requests.last().fields.queryItemValue("login"), QStringLiteral("false"));

    CloudServer trashServer;
    QVERIFY(trashServer.listen(QHostAddress::LocalHost));
    trashServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx","filesize":11,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":21}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":108}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109}})"},
        {"400 Bad Request", R"({"error":{"errorCode":110}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":11,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":30}]})"}
    };
    CloudBackup trash(settings, trashServer.endpoint());
    trash.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(trash.files().size(), 3);
    QVERIFY(!trash.canMoveToTrash(trash.files().at(0).toMap()));
    QVERIFY(trash.canMoveToTrash(trash.files().at(1).toMap()));
    QVERIFY(!trash.canMoveToTrash(trash.files().at(2).toMap()));
    trash.moveToTrash(trash.files().at(0).toMap());
    QCOMPARE(trashServer.requests.size(), 2);
    const auto current = trash.files().at(1).toMap();
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("storage limit")));
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("another account")));
    const auto filesBeforeExpiry = trash.files();
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("subscription has expired")));
    QCOMPARE(trash.files(), filesBeforeExpiry);
    trash.moveToTrash(current);
    QTRY_COMPARE(trash.files().size(), 2);
    QVERIFY(!trash.canMoveToTrash(current));
    QCOMPARE(trashServer.requests.at(5).path, QStringLiteral("/userdata/delete-file"));
    QCOMPARE(trashServer.requests.at(5).fields.queryItemValue("name"), QStringLiteral("Trip.gpx"));
    QVERIFY(!trashServer.requests.at(5).fields.hasQueryItem("updatetime"));
    QCOMPARE(trashServer.requests.at(6).path, QStringLiteral("/userdata/delete-file"));
    QCOMPARE(trashServer.requests.at(6).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));

    CloudServer partialServer;
    QVERIFY(partialServer.listen(QHostAddress::LocalHost));
    partialServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":11}]})"},
        {"200 OK", R"({"status":"ok"})"},
        {"500 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":11}]})"}
    };
    CloudBackup partial(settings, partialServer.endpoint());
    partial.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(partial.files().size(), 2);
    partial.moveToTrash(partial.files().first().toMap());
    QTRY_VERIFY(!partial.busy());
    QVERIFY(partial.error().contains(QStringLiteral("appearance settings were not")));
    QCOMPARE(partialServer.requests.size(), 5);
    QVERIFY(partial.files().first().toMap().value(QStringLiteral("deleted")).toBool());

    CloudServer restoreServer;
    QVERIFY(restoreServer.listen(QHostAddress::LocalHost));
    restoreServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":20},
          {"type":"GPX","name":"Missing.gpx","filesize":-1,"updatetimems":30}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":106,"message":"File not available"}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10}]})"}
    };
    CloudBackup restored(settings, restoreServer.endpoint());
    restored.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(restored.files().size(), 3);
    const auto marker = restored.files().at(1).toMap();
    QVERIFY(restored.canRestoreFromTrash(marker));
    QVERIFY(!restored.canRestoreFromTrash(restored.files().at(2).toMap()));
    restored.deleteVersion(marker);
    QCOMPARE(restoreServer.requests.size(), 2);
    restored.restoreFromTrash(marker);
    QTRY_VERIFY(!restored.busy());
    QVERIFY(!restored.error().isEmpty());
    QCOMPARE(restored.files().size(), 3);
    restored.restoreFromTrash(marker);
    QTRY_COMPARE(restored.files().size(), 1);
    QCOMPARE(restoreServer.requests.at(3).path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(restoreServer.requests.at(3).fields.queryItemValue("updatetime"), QStringLiteral("20"));
    QVERIFY(!restored.canRestoreFromTrash(marker));
}

void MapViewTest::reconcilesUncertainCloudDeletion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites.gpx","filesize":10,"updatetimems":10}]})";
    const QByteArray deleted = R"({"allFiles":[
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":10,"updatetimems":10},
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":-1,"updatetimems":20}]})";
    const QByteArray accepted = R"({"status":"ok"})";
    const QByteArray rejected = R"({"error":{"errorCode":106,"message":"File not available"}})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"500 Unavailable", "{}"}, {"500 Unavailable", "{}"}, {"200 OK", deleted},
        {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})", true},
        {"200 OK", inventory}, {"400 Bad Request", rejected, true},
        {"200 OK", inventory}, {"200 OK", accepted, true},
        {"200 OK", inventory}, {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})", true},
        {"200 OK", inventory}, {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", inventory}, {"200 OK", R"({"status":"ok","error":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 1);
    const auto original = cloud.files().first().toMap();
    cloud.moveToTrash(original);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    cloud.moveToTrash(original);
    cloud.deleteVersion(original);
    QCOMPARE(server.requests.size(), 3);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 2);
    const auto marker = cloud.files().last().toMap();
    QVERIFY(cloud.canRestoreFromTrash(marker));
    cloud.restoreFromTrash(marker);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("refresh", Qt::CaseInsensitive), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.restoreFromTrash(marker);
    QCOMPARE(server.requests.size(), 7);

    for (const int count : {9, 11}) {
        cloud.refresh();
        QTRY_COMPARE(cloud.files().size(), 1);
        cloud.deleteVersion(original);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), count);
        QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
        QVERIFY(cloud.result().isEmpty());
        QVERIFY(cloud.files().isEmpty());
    }

    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 14);
    QVERIFY2(cloud.error().contains("refresh", Qt::CaseInsensitive), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    cloud.deleteVersion(original);
    QCOMPARE(server.requests.size(), 14);

    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 17);
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(!cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
}

void MapViewTest::showsCloudStorageTotalsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":100,"updatetimems":30},
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":40,"updatetimems":20},
          {"type":"GPX","name":"gone.gpx","filesize":-1,"zipSize":900,"updatetimems":40},
          {"type":"GPX","name":"gone.gpx","filesize":10,"zipSize":20,"updatetimems":10},
          {"type":"GPX","name":"b.gpx","filesize":10,"zipSize":50,"updatetimems":50}]})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":100,"updatetimems":30},
          {"type":"GPX","name":"a.gpx","filesize":10,"updatetimems":20},
          {"type":"GPX","name":"b.gpx","filesize":10,"updatetimems":50},
          {"type":"GPX","name":"gone.gpx","filesize":-1,"zipSize":900,"updatetimems":40}]})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":"9007199254740991","updatetimems":30},
          {"type":"GPX","name":"b.gpx","filesize":10,"zipSize":1,"updatetimems":50}]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin(QStringLiteral("dev@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("cloudCurrentStorage") && item("cloudHistoryStorage"));
    auto *current = item("cloudCurrentStorage");
    auto *history = item("cloudHistoryStorage");
    QTRY_COMPARE(current->property("summary").toMap().value("bytes").toDouble(), 150.0);
    QCOMPARE(history->property("summary").toMap().value("bytes").toDouble(), 60.0);
    QVERIFY(!current->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(!history->property("summary").toMap().value("incomplete").toBool());
    auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    auto *touch = QTest::createTouchDevice();
    const QPoint bottom = scroll->mapToScene({8, scroll->height() * 3 / 4}).toPoint();
    const QPoint top = scroll->mapToScene({8, scroll->height() / 4}).toPoint();
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-initial.png"));
    for (int gesture = 0; gesture < 12 && !scroll->property("atYEnd").toBool(); ++gesture) {
        QTest::touchEvent(window, touch).press(0, bottom, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (bottom + top) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, top, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, top, window);
        QTRY_VERIFY(!scroll->property("moving").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-totals-scroll-%1.png").arg(gesture));
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    revealControl(current);
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-complete.png"));
    backup.refresh();
    QTRY_VERIFY(!backup.busy());
    QTRY_VERIFY(current->property("summary").toMap().value("incomplete").toBool());
    QCOMPARE(current->property("summary").toMap().value("bytes").toDouble(), 100.0);
    QVERIFY(history->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(current->property("text").toString().contains(QStringLiteral("some sizes unavailable")));
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-incomplete.png"));
    backup.refresh();
    QTRY_VERIFY(!backup.busy());
    QTRY_VERIFY(current->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(!history->isVisible());
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::guardsCloudSignInWithoutEmail()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104}})"},
        {"200 OK", R"({"status":"ok"})"}
    };
    CloudBackup backup(settings, server.endpoint());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("cloudEmail") && item("cloudEmail")->isVisible());
    auto *email = item("cloudEmail");
    auto *signIn = item("cloudSignIn");
    auto *createAccount = item("cloudCreateAccount");
    QVERIFY(signIn && signIn->isVisible() && !signIn->isEnabled());
    QVERIFY(createAccount && createAccount->isVisible() && !createAccount->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-cloud-email-empty.png"));

    email->forceActiveFocus();
    QTRY_VERIFY(email->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(email->setProperty("text", QStringLiteral("  ")));
    QVERIFY(!signIn->isEnabled());
    QVERIFY(!createAccount->isEnabled());
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(backup.error().isEmpty());
    QVERIFY(server.requests.isEmpty());

    QVERIFY(email->setProperty("text", QStringLiteral("dev@@example.org")));
    QVERIFY(!signIn->isEnabled());
    QVERIFY(!createAccount->isEnabled());
    auto *emailError = item("cloudEmailError");
    QTRY_VERIFY(emailError && emailError->isVisible());
    auto *errorAccessible = QAccessible::queryAccessibleInterface(emailError);
    auto *emailAccessible = QAccessible::queryAccessibleInterface(email);
    QVERIFY(errorAccessible && emailAccessible);
    QCOMPARE(errorAccessible->role(), QAccessible::AlertMessage);
    const auto validationMessage = errorAccessible->text(QAccessible::Name);
    QVERIFY(!validationMessage.isEmpty());
    QCOMPARE(emailAccessible->text(QAccessible::Description), validationMessage);
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(backup.error().isEmpty());
    QVERIFY(server.requests.isEmpty());

    QVERIFY(email->setProperty("text", QStringLiteral("\"dev\"@example.org")));
    QTRY_VERIFY(!emailError->isVisible());
    QVERIFY(emailAccessible->text(QAccessible::Description).isEmpty());
    QVERIFY(signIn->isEnabled());
    QVERIFY(createAccount->isEnabled());
    QVERIFY(email->setProperty("text", QStringLiteral(" dev+maps@bücher.example ")));
    QVERIFY(signIn->isEnabled());
    QVERIFY(createAccount->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-cloud-email-entered.png"));
    const auto position = sceneCenter(signIn);
    QVERIFY(window->contentItem()->contains(position));
    if (qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH")) {
        QVERIFY(compositorTap(position, window->devicePixelRatio()));
    } else {
        auto *touch = QTest::createTouchDevice();
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    }
    QTRY_VERIFY(item("cloudCode") && item("cloudCode")->isVisible());
    QTRY_VERIFY(!backup.busy());
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(server.requests.first().fields.queryItemValue("email", QUrl::FullyDecoded),
             QStringLiteral("dev+maps@bücher.example"));
}

void MapViewTest::opensCloudInventoryWithTouch()
{
    const qint64 now = 1785339599990LL;
    constexpr qint64 day = 24 * 3600 * 1000;
    QVERIFY(CloudBackup::trashDeletionAge(0, now).isEmpty());
    QCOMPARE(CloudBackup::trashDeletionAge(now + 1000, now), QStringLiteral("<1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - 61000, now), QStringLiteral("1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - 3661000, now), QStringLiteral("1 hr 1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - day, now), QStringLiteral("24 hr ago"));
    QVERIFY(CloudBackup::trashDeletionAge(now - day - 1000, now).startsWith(QStringLiteral("Yesterday, ")));
    QVERIFY(CloudBackup::trashDeletionAge(now - 2 * day, now).startsWith(QStringLiteral("Yesterday, ")));
    const auto oldDeletion = now - 2 * day - 1000;
    QCOMPARE(CloudBackup::trashDeletionAge(oldDeletion, now),
             QLocale().toString(QDateTime::fromMSecsSinceEpoch(oldDeletion), QStringLiteral("MMM d, HH:mm")));

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto activeInventory = cloudInventory;
    activeInventory.replace("1785339600010", "1785339599999");
    activeInventory.replace("]}", R"(,
        {"type":"GPX","name":"Older.gpx","filesize":-1,"updatetimems":1770000000000},
        {"type":"GPX","name":"Newer.gpx","filesize":-1,"updatetimems":1785339599990},
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":-1,"updatetimems":1785339599995}]})");
    const QByteArray appearance = R"({"type":"GPX","file":"/tracks/Trips/River.gpx","color":"#ff123456"})";
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"400 Bad Request", R"({"error":{"errorCode":105}})"},
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", activeInventory},
        {"200 OK", MapDownloadFixtures::archiveBytes("River.gpx", waypointGroupGpx, true)},
        {"200 OK", CloudGpx::encodeGzip(appearance)},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"200 OK", activeInventory},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_CLOUD_PHONE_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        window->grabWindow();
        const auto position = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(position), name);
        if (qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH"))
            QVERIFY(compositorTap(position, window->devicePixelRatio()));
        else {
            QTest::touchEvent(window, touch).press(0, position, window);
            QTest::touchEvent(window, touch).release(0, position, window);
        }
    };
    QTRY_VERIFY(item("cloudEmail") && item("cloudEmail")->isVisible());
    backup.begin(QStringLiteral("dev@@example.org"), true);
    auto *error = item("cloudBackupError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessible = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::AlertMessage);
    QCOMPARE(accessible->text(QAccessible::Name), backup.error());
    QVERIFY(!backup.error().isEmpty());
    QVERIFY(server.requests.isEmpty());
    QVERIFY(item("cloudEmail")->setProperty("text", QStringLiteral("dev@example.org")));
    tap("cloudSignIn");
    QTRY_VERIFY(item("cloudCode") && item("cloudCode")->isVisible());
    QTRY_VERIFY(backup.error().isEmpty());
    QTRY_VERIFY(!error->isVisible());
    QVERIFY(item("cloudVerify") && !item("cloudVerify")->isEnabled());
    QVERIFY(item("cloudCode")->setProperty("text", QStringLiteral("  ")));
    QVERIFY(!item("cloudVerify")->isEnabled());
    QVERIFY(item("cloudResendCode") && !item("cloudResendCode")->isVisible());
    const auto requestCount = server.requests.size();
    tap("cloudCodeMissing");
    QTRY_VERIFY(item("cloudCodeHelp") && item("cloudCodeHelp")->isVisible());
    QVERIFY(item("cloudResendCode")->isVisible());
    QCOMPARE(server.requests.size(), requestCount);
    QVERIFY(item("cloudCode")->setProperty("text", QStringLiteral("123456")));
    QTRY_VERIFY(item("cloudVerify")->isEnabled());
    tap("cloudVerify");
    QTRY_VERIFY(!backup.busy() && !backup.error().isEmpty());
    QCOMPARE(backup.state(), CloudBackup::CodeRequired);
    QVERIFY(item("cloudVerify")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-cloud-verification.png"));
    tap("cloudVerify");
    QTRY_VERIFY(item("cloudFileName") && item("cloudFileName")->isVisible());
    QTRY_VERIFY(item("cloudFileSourceModified") && item("cloudFileSourceModified")->isVisible());
    const auto sourceModified = QDateTime::fromMSecsSinceEpoch(1785339500000LL);
    QCOMPARE(item("cloudFileSourceModified")->property("text").toString(),
             QStringLiteral("Source modified: %1").arg(QLocale().toString(sourceModified, QLocale::ShortFormat)));
    QTRY_VERIFY(item("cloudCompressedSize") && item("cloudCompressedSize")->isVisible());
    QVERIFY(item("cloudCompressedSize")->property("text").toString().startsWith(QStringLiteral("Compressed size:")));
    auto *versionTime = item("cloudLastBackupTime");
    QVERIFY(versionTime && versionTime->isVisible());
    QVERIFY(versionTime->property("text").toString().startsWith(QStringLiteral("Latest listed cloud file version:")));
    QCOMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Trips/River.gpx"));
    auto *versionFilter = item("cloudVersionFilter");
    auto *retention = item("cloudTrashRetention");
    QVERIFY(versionFilter && retention && !retention->isVisible());
    auto *cloudPage = item("cloudBackupPage");
    QVERIFY(cloudPage);
    auto *trashClock = cloudPage->findChild<QObject *>(QStringLiteral("cloudTrashClock"));
    QVERIFY(trashClock && !trashClock->property("running").toBool());
    const auto selectTrash = [&] {
        revealControl(versionFilter);
        tap("cloudVersionFilter");
        auto *popup = versionFilter->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(versionFilter->property("currentIndex").toInt(), 3);
    };
    selectTrash();
    QTRY_VERIFY(retention->isVisible());
    QVERIFY(retention->property("text").toString().contains(QStringLiteral("30 days")));
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("favorites.gpx"));
    QTRY_VERIFY(trashClock->property("running").toBool());
    constexpr qint64 favoritesDeletedAt = 1785339599995LL;
    auto *trashSummary = item("cloudFileSummary");
    QVERIFY(trashSummary);
    QVERIFY(cloudPage->setProperty("trashNow", double(favoritesDeletedAt)));
    QCOMPARE(trashSummary->property("text").toString(), QStringLiteral("FAVOURITES · Deleted: <1 min ago"));
    QVERIFY(cloudPage->setProperty("trashNow", double(favoritesDeletedAt + 60000)));
    QCOMPARE(trashSummary->property("text").toString(), QStringLiteral("FAVOURITES · Deleted: 1 min ago"));
    QVERIFY(cloudPage->setProperty("trashNow", -1.0));
    QCOMPARE(cloudPage->property("trashNow").toLongLong(), -1);
    QSignalSpy ticks(trashClock, SIGNAL(triggered()));
    QVERIFY(ticks.isValid());
    QVERIFY(trashClock->setProperty("interval", 25));
    QTRY_VERIFY(!ticks.isEmpty());
    QVERIFY(cloudPage->property("trashNow").toLongLong() > 0);
    QVERIFY(trashClock->setProperty("interval", 60000));
    QVERIFY(item("cloudFileSourceModified") && !item("cloudFileSourceModified")->isVisible());
    const auto monthText = [](qint64 timestamp) {
        return QLocale().toString(QDateTime::fromMSecsSinceEpoch(timestamp).date(), QStringLiteral("MMMM yyyy"));
    };
    const auto visibleMonths = [window] {
        QStringList months;
        QList<QQuickItem *> pending{window->contentItem()};
        while (!pending.isEmpty()) {
            auto *candidate = pending.takeFirst();
            if (candidate->objectName() == QStringLiteral("cloudTrashMonth") && candidate->isVisible())
                months.append(candidate->property("text").toString());
            pending.append(candidate->childItems());
        }
        return months;
    };
    const QStringList expectedMonths{monthText(1785339599995LL), monthText(1770000000000LL)};
    QTRY_COMPARE(visibleMonths(), expectedMonths);
    auto *categoryFilter = item("cloudCategoryFilter");
    QVERIFY(categoryFilter && categoryFilter->setProperty("currentIndex", 2));
    auto *emptyInventory = item("cloudInventoryEmpty");
    QVERIFY(emptyInventory && !emptyInventory->isVisible());
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Newer.gpx"));
    QTRY_COMPARE(item("cloudFileSummary")->property("text").toString(),
                 QStringLiteral("GPX · %1").arg(backup.trashDeletionDescription(
                     1785339599990LL, cloudPage->property("trashNow").toLongLong())));
    QTRY_COMPARE(visibleMonths(), expectedMonths);
    saveScreenshot(window, QStringLiteral("phone-cloud-trash-deletion-age.png"));
    auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    if (!qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH")) {
        const QPoint bottom(8, window->height() * 3 / 4);
        const QPoint top(8, window->height() / 4);
        for (int gesture = 0; gesture < 8 && !scroll->property("atYEnd").toBool(); ++gesture) {
            QTest::touchEvent(window, touch).press(0, bottom, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).move(0, (bottom + top) / 2, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).move(0, top, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).release(0, top, window);
            QTRY_VERIFY(!scroll->property("moving").toBool());
        }
        QVERIFY(scroll->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-trash-months.png"));
        QVERIFY(scroll->setProperty("contentY", scroll->property("originY")));
    }
    QVERIFY(categoryFilter->setProperty("currentIndex", 0));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!retention->isVisible());
    QVERIFY(!trashClock->property("running").toBool());
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Trips/River.gpx"));
    QVERIFY(visibleMonths().isEmpty());
    // Both filters apply: the favorites entry is in Trash, so it is absent
    // from Current files even though the unfiltered inventory is populated.
    QVERIFY(categoryFilter->setProperty("currentIndex", 1));
    QVERIFY(versionFilter->setProperty("currentIndex", 1));
    QTRY_VERIFY(emptyInventory->isVisible());
    QCOMPARE(emptyInventory->property("text").toString(), QStringLiteral("No files match this view"));
    QVERIFY(categoryFilter->setProperty("currentIndex", 0));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!emptyInventory->isVisible());
    tap("cloudAutoSync");
    QVERIFY(backup.autoSync());
    tap("cloudCategoryGPX");
    QVERIFY(backup.syncCategoryEnabled("GPX"));
    tap("cloudCategoryGPX");
    QVERIFY(!backup.syncCategoryEnabled("GPX"));
    tap("cloudAutoSync");
    QVERIFY(!backup.autoSync());
    QTRY_VERIFY(item("cloudLastManualRestoreTime") && !item("cloudLastManualRestoreTime")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-cloud-inventory.png"));
    if (!qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH")) {
        QQuickItem *inventoryView = item("cloudFileName")->parentItem();
        while (inventoryView && !inventoryView->property("atYEnd").isValid())
            inventoryView = inventoryView->parentItem();
        QVERIFY(inventoryView);
        const QPoint start(8, window->height() * 3 / 4);
        const QPoint end(8, window->height() / 4);
        const auto drag = [&](const QPoint &from, const QPoint &to) {
            QTest::touchEvent(window, touch).press(0, from, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).move(0, (from + to) / 2, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).move(0, to, window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).release(0, to, window);
            QTRY_VERIFY(!inventoryView->property("moving").toBool());
        };
        for (int gesture = 0; gesture < 8 && !inventoryView->property("atYEnd").toBool(); ++gesture)
            drag(start, end);
        QVERIFY(inventoryView->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-inventory-scrolled.png"));
        for (int gesture = 0; gesture < 8 && !inventoryView->property("atYBeginning").toBool(); ++gesture)
            drag(end, start);
        QVERIFY(inventoryView->property("atYBeginning").toBool());
    }
    tap("restoreCloudGpx");
    QTRY_VERIFY(!backup.result().isEmpty());
    QTRY_VERIFY(item("cloudLastManualRestoreTime") && item("cloudLastManualRestoreTime")->isVisible());
    QVERIFY(item("cloudLastManualRestoreTime")->property("text").toString().startsWith(QStringLiteral("Last completed manual item restore:")));
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/River.gpx"));
    QCOMPARE(tracks.appearance(0).value("color").toString(), QStringLiteral("#ff123456"));
    QTest::qWait(250); // Allow Kirigami's inline message to finish opening.
    saveScreenshot(window, QStringLiteral("phone-cloud-restore.png"));
    tap("uploadCloudGpx");
    tap("confirmCloudUpload");
    QTRY_VERIFY(!backup.busy());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QTRY_VERIFY(item("cloudLastManualUploadTime") && item("cloudLastManualUploadTime")->isVisible());
    QVERIFY(item("cloudLastManualUploadTime")->property("text").toString().startsWith(QStringLiteral("Last completed manual item backup:")));
    QCOMPARE(server.requests.size(), 10);
    QCOMPARE(uploadedData(server.requests.at(7), "Trips/River.gpx"), waypointGroupGpx);
    QCOMPARE(QJsonDocument::fromJson(uploadedData(server.requests.at(8), "Trips/River.gpx.info"))
                 .object().value("color").toString(), QStringLiteral("#ff123456"));
    QTest::qWait(250);
    saveScreenshot(window, QStringLiteral("phone-cloud-upload.png"));
    auto *deleteDialog = window->findChild<QObject *>(QStringLiteral("confirmCloudVersionDeleteDialog"));
    QVERIFY(deleteDialog);
    auto *page = item("cloudBackupPage");
    QVERIFY(page);
    QVERIFY(scroll);
    const auto swipeStart = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.8}).toPoint();
    const auto swipeEnd = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.2}).toPoint();
    for (int swipe = 0; swipe < 8 && !scroll->property("atYEnd").toBool(); ++swipe) {
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, swipeStart, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, swipeStart + (swipeEnd - swipeStart) * step / 12, window).commit();
        }
        sequence.release(0, swipeEnd, window).commit();
        QTRY_VERIFY(!scroll->property("moving").toBool());
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-cloud-restore-scrolled.png"));
    QVERIFY(QMetaObject::invokeMethod(scroll, "cancelFlick"));
    QTRY_VERIFY(item("deleteCloudVersion") && item("deleteCloudVersion")->isEnabled());
    const auto offset = scroll->property("contentY").toReal()
        + scroll->mapFromScene(sceneCenter(item("deleteCloudVersion"))).y() - scroll->height() / 2;
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    QVERIFY(scroll->setProperty("contentY", qBound(origin, offset, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(item("deleteCloudVersion")))));
    tap("deleteCloudVersion");
    QTRY_VERIFY(deleteDialog->property("opened").toBool());
    tap("cancelCloudVersionDelete");
    QTRY_VERIFY(!deleteDialog->property("visible").toBool());
    QCOMPARE(server.requests.size(), 10);
    tap("deleteCloudVersion");
    QTRY_VERIFY(deleteDialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-cloud-delete-version.png"));
    tap("confirmCloudVersionDelete");
    QTRY_COMPARE(server.requests.size(), 12);
    QTRY_VERIFY(!backup.busy());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QCOMPARE(server.requests.at(10).path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(server.requests.at(10).fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QVERIFY(backup.files().isEmpty());
    QTRY_VERIFY(emptyInventory->isVisible());
    QCOMPARE(emptyInventory->property("text").toString(), QStringLiteral("No cloud files"));
    selectTrash();
    QTRY_VERIFY(retention->isVisible());
    QTRY_COMPARE(emptyInventory->property("text").toString(), QStringLiteral("Trash is empty"));
    saveScreenshot(window, QStringLiteral("phone-cloud-trash-empty.png"));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!retention->isVisible());
    revealControl(item("cloudSignOut"));
    tap("cloudSignOut");
    auto *signOutDialog = window->findChild<QObject *>(QStringLiteral("confirmCloudSignOutDialog"));
    QTRY_VERIFY(signOutDialog && signOutDialog->property("opened").toBool());
    tap("confirmCloudSignOut");
    QTRY_VERIFY(item("cloudEmail")->isVisible());
    QCOMPARE(backup.state(), CloudBackup::SignedOut);
}

void MapViewTest::confirmsCloudSignOutWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin(QStringLiteral("dev@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("cloudBackupPage") && item("cloudSignOut"));
    auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    saveScreenshot(window, QStringLiteral("phone-cloud-signed-in.png"));

    auto *touch = QTest::createTouchDevice();
    const QPoint bottom = scroll->mapToScene({8, scroll->height() * 3 / 4}).toPoint();
    const QPoint top = scroll->mapToScene({8, scroll->height() / 4}).toPoint();
    for (int gesture = 0; gesture < 8 && !scroll->property("atYEnd").toBool(); ++gesture) {
        QTest::touchEvent(window, touch).press(0, bottom, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (bottom + top) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, top, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, top, window);
        QTRY_VERIFY(!scroll->property("moving").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-signed-in-scroll-%1.png").arg(gesture));
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    revealControl(item("cloudSignOut"));
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        const QPoint point = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(point), name);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap("cloudSignOut");
    auto *signOutDialog = window->findChild<QObject *>(QStringLiteral("confirmCloudSignOutDialog"));
    QTRY_VERIFY(signOutDialog && signOutDialog->property("opened").toBool());
    QCOMPARE(backup.state(), CloudBackup::SignedIn);
    saveScreenshot(window, QStringLiteral("phone-cloud-sign-out.png"));
    const qreal left = signOutDialog->property("x").toReal();
    const qreal right = left + signOutDialog->property("width").toReal();
    QVERIFY2(left > 0 && right < window->width(),
             qPrintable(QStringLiteral("Dialog [%1, %2] in window width %3").arg(left).arg(right).arg(window->width())));
    tap("cancelCloudSignOut");
    QTRY_VERIFY(!signOutDialog->property("visible").toBool());
    QCOMPARE(backup.state(), CloudBackup::SignedIn);
    QCOMPARE(server.requests.size(), 2);
    tap("cloudSignOut");
    QTRY_VERIFY(signOutDialog->property("opened").toBool());
    tap("confirmCloudSignOut");
    QTRY_VERIFY(item("cloudEmail")->isVisible());
    QCOMPARE(backup.state(), CloudBackup::SignedOut);
}

void MapViewTest::reviewsCloudConflictWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray current = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235,"clienttimems":1000}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", current},
        {"200 OK", current}, {"200 OK", current},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235},{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":110,"updatetimems":1237}]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    backup.begin("sync@example.org", true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    backup.setSyncCategoryEnabled("FAVOURITES", true);
    backup.setAutoSync(true);
    backup.syncNow();
    QTRY_VERIFY(!backup.busy() && !backup.conflict().isEmpty());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("cloudConflictLocal") && item("cloudConflictLocal")->isVisible());
    QTRY_VERIFY(item("cloudConflictRemote") && item("cloudConflictRemote")->isVisible());
    QCOMPARE(backup.conflict().value("remoteRow").toMap().value("sourceModified").toLongLong(), 1000LL);
    QTRY_VERIFY(item("cloudConflictSourceModified") && item("cloudConflictSourceModified")->isVisible());
    QVERIFY(item("cloudConflictSourceModified")->property("text").toString().startsWith(QStringLiteral("Cloud source modified:")));
    saveScreenshot(window, QStringLiteral("phone-cloud-conflict-review.png"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        const auto position = sceneCenter(item(name));
        QVERIFY(window->contentItem()->contains(position));
        if (qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH"))
            QVERIFY(compositorTap(position, window->devicePixelRatio()));
        else {
            QTest::touchEvent(window, touch).press(0, position, window);
            QTest::touchEvent(window, touch).release(0, position, window);
        }
    };
    tap("resolveCloudConflictLocal");
    tap("confirmCloudConflictLocal");
    QTRY_VERIFY(!backup.busy() && backup.conflict().isEmpty());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QCOMPARE(backup.files().size(), 2);
}

void MapViewTest::reviewsCloudFavoriteChoiceWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    backup.begin("personal@example.org", true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    backup.setSyncCategoryEnabled("FAVOURITES", true);
    backup.setAutoSync(true);
    backup.syncNow();
    QTRY_VERIFY(!backup.busy() && !backup.conflict().isEmpty());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("resolveCloudConflictCloud") && item("resolveCloudConflictCloud")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-cloud-favorites-conflict.png"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        const auto position = sceneCenter(item(name));
        QVERIFY(window->contentItem()->contains(position));
        if (qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH"))
            QVERIFY(compositorTap(position, window->devicePixelRatio()));
        else {
            QTest::touchEvent(window, touch).press(0, position, window);
            QTest::touchEvent(window, touch).release(0, position, window);
        }
    };
    tap("resolveCloudConflictCloud");
    auto *dialog = window->findChild<QObject *>("confirmCloudConflictCloudDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap("confirmCloudConflictCloud");
    QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(server.requests.size() >= 4, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!backup.busy(), 5000);
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QVERIFY(backup.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 2);
}

void MapViewTest::resolvesPersonalCloudConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"500 Unavailable", "{}"},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("personal@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 1);
    const auto path = directory.filePath("favorites.gpx");
    const auto saved = directory.filePath("favorites-saved.gpx");
    QFile original(path);
    QVERIFY(original.open(QIODevice::ReadOnly));
    const auto originalBytes = original.readAll();
    original.close();
    bool sabotaged = false;
    const auto connection = connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        sabotaged = QFile::rename(path, saved) && QDir().mkdir(path);
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(sabotaged);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(server.requests.size(), 7);
    QFile retained(saved);
    QVERIFY(retained.open(QIODevice::ReadOnly));
    QCOMPARE(retained.readAll(), originalBytes);
    retained.close();
    disconnect(connection);
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(saved, path));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 2);
    QVERIFY(favorites.groups().contains("personal"));
    QVERIFY(favorites.groups().contains("personal (local copy 1)"));
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(favorites.favoriteDetails(1).value("name").toString(), QStringLiteral("Cloud home"));
    Favorites reopened(directory.filePath("favorites.gpx"));
    QCOMPARE(reopened.rowCount(), 2);
}

void MapViewTest::persistsCloudConflictPauseBeforeRestore_data()
{
    QTest::addColumn<bool>("writeFailure");
    QTest::newRow("persists-before-replacing") << false;
    QTest::newRow("keeps-original-on-write-failure") << true;
}

void MapViewTest::persistsCloudConflictPauseBeforeRestore()
{
    QFETCH(bool, writeFailure);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath("sync.ini");
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("pause@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    if (writeFailure) {
        QVERIFY(QFile::rename(settingsPath, directory.filePath("saved.ini")));
        QVERIFY(QDir().mkdir(settingsPath));
    }

    bool staged = false;
    QByteArray onDiskWhenStaged;
    connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        staged = true;
        QFile savedSettings(settingsPath);
        if (savedSettings.open(QIODevice::ReadOnly))
            onDiskWhenStaged = savedSettings.readAll();
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(!cloud.autoSync());
    if (writeFailure) {
        QVERIFY2(cloud.error().contains("pause"), qPrintable(cloud.error()));
        QVERIFY(!cloud.conflict().isEmpty());
        QVERIFY(!staged);
        QCOMPARE(favorites.rowCount(), 1);
        QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    } else {
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QVERIFY(cloud.conflict().isEmpty());
        QVERIFY(staged);
        QVERIFY(onDiskWhenStaged.contains("\\enabled=false\n"));
        QCOMPARE(favorites.rowCount(), 2);
    }
}

void MapViewTest::cloudConflictPauseProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_DIR"));
        const bool fail = qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_FAIL") == "1";
        const auto prefsPath = directory.filePath("sync.ini");
        const auto savedPath = directory.filePath("sync.saved");
        QSettings prefs(prefsPath, QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        PlaceBackup local(favorites, tracks);
        if (phase == "first")
            QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
        CloudBackup cloud(prefs, QUrl(qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_ENDPOINT")));
        cloud.setLocalBackup(local);
        cloud.begin("pause-restart@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (phase == "first") {
            cloud.setSyncCategoryEnabled("FAVOURITES", true);
            cloud.setAutoSync(true);
            cloud.syncNow();
            QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
            prefs.sync();
            QCOMPARE(prefs.status(), QSettings::NoError);
            if (fail) {
                QVERIFY(QFile::rename(prefsPath, savedPath));
                QVERIFY(QDir().mkdir(prefsPath));
            }
            cloud.resolveConflictWithCloud();
            QTRY_VERIFY(!cloud.busy());
            if (fail) {
                QVERIFY(cloud.error().contains("pause"));
                QVERIFY(!cloud.conflict().isEmpty());
                QCOMPARE(favorites.rowCount(), 1);
                QVERIFY(QDir().rmdir(prefsPath));
                QVERIFY(QFile::rename(savedPath, prefsPath));
            } else {
                QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
                QVERIFY(cloud.conflict().isEmpty());
                QCOMPARE(favorites.rowCount(), 2);
            }
        } else {
            QCOMPARE(cloud.autoSync(), fail);
            QCOMPARE(favorites.rowCount(), fail ? 1 : 2);
            QStringList names;
            for (int row = 0; row < favorites.rowCount(); ++row)
                names.append(favorites.favoriteDetails(row).value("name").toString());
            QVERIFY(names.contains(QStringLiteral("Local home")));
            QCOMPARE(names.contains(QStringLiteral("Cloud home")), !fail);
            if (fail) {
                cloud.syncNow();
                QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
                cloud.resolveConflictWithCloud();
                QTRY_VERIFY(!cloud.busy());
                QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
                QVERIFY(!cloud.autoSync());
                QCOMPARE(favorites.rowCount(), 2);
            }
        }
        return;
    }

    for (const bool fail : {false, true}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        CloudServer fixture;
        QVERIFY(fixture.listen(QHostAddress::LocalHost));
        const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
        const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
        fixture.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
            {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
            {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
        };
        for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
            QProcess child;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("OSMLIN_CLOUD_PAUSE_PHASE", step);
            environment.insert("OSMLIN_CLOUD_PAUSE_DIR", directory.path());
            environment.insert("OSMLIN_CLOUD_PAUSE_ENDPOINT", fixture.endpoint().toString());
            environment.insert("OSMLIN_CLOUD_PAUSE_FAIL", fail ? "1" : "0");
            child.setProcessEnvironment(environment);
            child.start(QCoreApplication::applicationFilePath(), {"cloudConflictPauseProcessRestart"});
            QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
            const auto output = child.readAllStandardOutput() + child.readAllStandardError();
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        }
        QCOMPARE(fixture.requests.size(), fail ? 10 : 7);
    }
}

void MapViewTest::retainsUnsupportedCloudGpxConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    auto remoteData = waypointGroupGpx;
    remoteData.replace("Bridge", "Cloud Bridge");
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1235},
        {"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1236}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"500 Internal Server Error", R"({"error":{"message":"unavailable"}})"},
        {"200 OK", CloudGpx::encodeGzip(remoteData)},
        {"200 OK", CloudGpx::encodeGzip(R"({"type":"GPX","file":"/tracks/Trip.gpx","color":"#ff123456"})")}
    };
    QByteArray originalData;
    QByteArray originalInfo;
    QString originalMarkerId;
    for (const bool restart : {false, true}) {
        QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        if (!restart) {
            QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
            QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
        }
        QCOMPARE(tracks.rowCount(), 1);
        PlaceBackup local(favorites, tracks);
        const auto before = local.prepareCloudItem("GPX", tracks.fileName(0));
        QVERIFY(!before.data.isEmpty());
        QVERIFY(!before.info.isEmpty());
        if (!restart) {
            originalData = before.data;
            originalInfo = before.info;
        } else {
            QCOMPARE(before.data, originalData);
            QCOMPARE(before.info, originalInfo);
        }
        CloudBackup cloud(settings, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("gpx@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (!restart) {
            cloud.setSyncCategoryEnabled("GPX", true);
            cloud.setAutoSync(true);
        } else {
            QVERIFY(cloud.autoSync());
            QVERIFY(cloud.syncCategoryEnabled("GPX"));
        }
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
        QCOMPARE(cloud.conflict().value("type").toString(), QStringLiteral("GPX"));
        const auto conflict = cloud.conflict();
        const auto requests = server.requests.size();
        cloud.resolveConflictWithCloud();
        QVERIFY(!cloud.busy());
        QCOMPARE(cloud.conflict(), conflict);
        QCOMPARE(server.requests.size(), requests);
        QCOMPARE(tracks.rowCount(), 1);
        const auto after = local.prepareCloudItem("GPX", tracks.fileName(0));
        QCOMPARE(after.data, originalData);
        QCOMPARE(after.info, originalInfo);
        if (restart) {
            MapMarkers markers(directory.filePath("markers.json"), nullptr, &tracks);
            QVERIFY(markers.setWaypointCategories("Trip.gpx", {QStringLiteral("Walks")}));
            QCOMPARE(markers.activeMarkers().size(), 1);
            const auto markerId = markers.activeMarkers().first().id;
            originalMarkerId = markerId;
            const auto remote = conflict.value("remoteRow").toMap();
            QVERIFY(cloud.canRestore(remote));
            cloud.restore(remote);
            QTRY_VERIFY(!cloud.busy() && !cloud.error().isEmpty());
            QCOMPARE(tracks.rowCount(), 1);
            QCOMPARE(cloud.conflict(), conflict);
            cloud.restore(remote);
            QTRY_VERIFY(!cloud.busy() && !cloud.result().isEmpty());
            QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
            QCOMPARE(tracks.rowCount(), 2);
            QVERIFY(tracks.rowForFile(QStringLiteral("Trip (2).gpx")) >= 0);
            const auto original = local.prepareCloudItem("GPX", QStringLiteral("Trip.gpx"));
            QCOMPARE(original.data, originalData);
            QCOMPARE(original.info, originalInfo);
            QCOMPARE(markers.selectedWaypointCategories("Trip.gpx"), QStringList{QStringLiteral("Walks")});
            QCOMPARE(markers.activeMarkers().size(), 1);
            QCOMPARE(markers.activeMarkers().first().id, markerId);
            QCOMPARE(cloud.conflict(), conflict);
        }
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    // Reconstruct the local models after the remote copy has been imported.
    Favorites reopenedFavorites(directory.filePath("favorites.gpx"));
    Tracks reopenedTracks(directory.filePath("tracks"));
    QCOMPARE(reopenedTracks.rowCount(), 2);
    QVERIFY(reopenedTracks.rowForFile(QStringLiteral("Trip.gpx")) >= 0);
    QVERIFY(reopenedTracks.rowForFile(QStringLiteral("Trip (2).gpx")) >= 0);
    PlaceBackup reopenedLocal(reopenedFavorites, reopenedTracks);
    const auto reopenedOriginal = reopenedLocal.prepareCloudItem("GPX", QStringLiteral("Trip.gpx"));
    QCOMPARE(reopenedOriginal.data, originalData);
    QCOMPARE(reopenedOriginal.info, originalInfo);
    const auto reopenedCopy = reopenedLocal.prepareCloudItem("GPX", QStringLiteral("Trip (2).gpx"));
    QCOMPARE(reopenedCopy.data, remoteData);
    MapMarkers reopenedMarkers(directory.filePath("markers.json"), nullptr, &reopenedTracks);
    QCOMPARE(reopenedMarkers.selectedWaypointCategories("Trip.gpx"), QStringList{QStringLiteral("Walks")});
    QCOMPARE(reopenedMarkers.activeMarkers().size(), 1);
    QCOMPARE(reopenedMarkers.activeMarkers().first().id, originalMarkerId);
    QCOMPARE(server.requests.size(), 9);
    for (const auto &request : std::as_const(server.requests))
        QVERIFY(!request.path.endsWith(QLatin1String("/upload-file")));
}

void MapViewTest::mergesCloudHistoryConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    const auto historyDir = directory.filePath("history");
    QVERIFY(QDir().mkpath(historyDir));
    const auto historyPath = historyDir + "/history.json";
    SearchHistory history(historyPath);
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&history);
    const auto entry = [](const QString &name, qint64 time, const QString &description, const QString &address) {
        return QJsonObject{{"latitude", 1.0}, {"longitude", 2.0}, {"pointDescription", description},
                           {"displayName", name}, {"address", address}, {"source", "SEARCH"},
                           {"lastAccessedTime", time}};
    };
    const QJsonArray initial{
        entry("Local only", 100, "location#Local only", ""),
        entry("Local newer", 300, "poi#Same#old-icon", "local"),
        entry("Tie", 200, "location#Tie", "local"),
        entry("Cloud newer", 100, "location#Cloud newer", "local")};
    QVERIFY(history.importBackup(initial));
    const QJsonArray incoming{
        entry("Cloud only", 150, "location#Cloud only", ""),
        entry("Different display", 200, "poi#Same#new-icon", "cloud"),
        entry("Tie", 200, "location#Tie", "cloud"),
        entry("Cloud newer", 400, "location#Cloud newer", "cloud")};
    const QByteArray remote = QJsonDocument(QJsonObject{{"items", incoming}}).toJson();
    const QByteArray inventory = R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":1234},{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":1235}]})";
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"500 Unavailable", "{}"},
        {"200 OK", inventory}, {"200 OK", QByteArray("not gzip")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(R"({"items":[{}]})")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("history@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("SEARCH_HISTORY", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto before = history.backupEntries();
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    SearchHistory afterInvalid(historyPath);
    const auto persisted = afterInvalid.backupEntries();
    QCOMPARE(persisted.size(), before.size());
    for (const auto &item : before)
        QVERIFY(persisted.contains(item));
    // Fail the atomic history write without relying on filesystem permissions.
    const auto heldDir = directory.filePath("history-held");
    QVERIFY(QDir().rename(historyDir, heldDir));
    QFile obstruction(historyDir);
    QVERIFY(obstruction.open(QIODevice::WriteOnly));
    obstruction.close();
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(obstruction.remove());
    QVERIFY(QDir().rename(heldDir, historyDir));
    SearchHistory afterWriteFailure(historyPath);
    const auto savedBefore = afterWriteFailure.backupEntries();
    QCOMPARE(savedBefore.size(), before.size());
    for (const auto &item : before)
        QVERIFY(savedBefore.contains(item));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.last().fields.queryItemValue("updatetime"), QStringLiteral("1235"));
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(!cloud.autoSync());
    const auto merged = history.backupEntries();
    QCOMPARE(merged.size(), 5);
    const auto find = [&merged](const QString &name) {
        for (const auto &item : merged) {
            const auto object = item.toObject();
            if (object.value("displayName").toString() == name)
                return object;
        }
        return QJsonObject{};
    };
    QVERIFY(!find("Local only").isEmpty());
    QVERIFY(!find("Cloud only").isEmpty());
    QCOMPARE(find("Local newer").value("address").toString(), QStringLiteral("local"));
    QCOMPARE(find("Tie").value("address").toString(), QStringLiteral("local"));
    QCOMPARE(find("Cloud newer").value("address").toString(), QStringLiteral("cloud"));
    SearchHistory reopened(historyPath);
    const auto restored = reopened.backupEntries();
    QCOMPARE(restored.size(), merged.size());
    for (const auto &item : merged)
        QVERIFY(restored.contains(item));
}

void MapViewTest::mergesCloudNavigationHistoryConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    SearchHistory search(directory.filePath("search.json"));
    QVERIFY(navigation.record("Local", {}, QPointF(24.11, 56.94)));
    QVERIFY(search.record("Search", {}, QPointF(24.12, 56.95)));
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
    SearchHistory remoteHistory(directory.filePath("remote.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(remoteHistory.record("Cloud", {}, QPointF(24.13, 56.96)));
    const auto remote = QJsonDocument(QJsonObject{{"items", remoteHistory.backupEntries()}}).toJson();
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":1235}]})";
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", QByteArray("not gzip")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("navigation@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
    QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    QCOMPARE(cloud.conflict().value("type").toString(), QStringLiteral("NAVIGATION_HISTORY"));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 1);
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(!cloud.autoSync());
    QCOMPARE(navigation.count(), 2);
    QCOMPARE(search.count(), 1);
    SearchHistory reopened(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 2);
    QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
}

void MapViewTest::syncsCloudNavigationHistoryAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(navigation.record("Destination", {}, QPointF(24.11, 56.94)));
    PlaceBackup local(favorites, tracks);
    local.setNavigationHistory(&navigation);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":1234}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", inventory},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory}, {"200 OK", inventory}
    };
    {
        CloudBackup cloud(settings, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("navigation@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
        cloud.setAutoSync(true);
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QCOMPARE(server.requests.size(), 5);
        QCOMPARE(server.requests.at(3).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
        QCOMPARE(server.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
        QVERIFY(!uploadedData(server.requests.at(3), "navigation_history.json").isEmpty());
    }
    settings.sync();
    {
        QSettings reopened(directory.filePath("sync.ini"), QSettings::IniFormat);
        CloudBackup cloud(reopened, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("navigation@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
        QVERIFY(cloud.autoSync());
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QCOMPARE(server.requests.size(), 8);
    }
}

void MapViewTest::cloudNavigationSyncProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_DIR"));
        QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        SearchHistory history(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
        PlaceBackup local(favorites, tracks);
        local.setNavigationHistory(&history);
        if (phase == "first")
            QVERIFY(history.record("Destination", {}, QPointF(24.11, 56.94)));
        else
            QCOMPARE(history.count(), 1);
        CloudBackup cloud(prefs, QUrl(qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_ENDPOINT")));
        cloud.setLocalBackup(local);
        cloud.begin("navigation-restart@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (phase == "first") {
            cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
            cloud.setAutoSync(true);
        } else {
            QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
            QVERIFY(cloud.autoSync());
            QVERIFY(cloud.lastSyncTime() > 0);
        }
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":1234}]})";
    fixture.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", inventory},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory}, {"200 OK", inventory}
    };
    for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_PHASE", step);
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_DIR", directory.path());
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_ENDPOINT", fixture.endpoint().toString());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"cloudNavigationSyncProcessRestart"});
        QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
        const auto output = child.readAllStandardOutput() + child.readAllStandardError();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }
    QCOMPARE(fixture.requests.size(), 8);
    QCOMPARE(fixture.requests.at(3).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
    QCOMPARE(fixture.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
    QVERIFY(!uploadedData(fixture.requests.at(3), "navigation_history.json").isEmpty());
}

void MapViewTest::togglesCloudNavigationCategoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QJsonArray files;
    for (int i = 0; i < 12; ++i)
        files.append(QJsonObject{{"type", "GPX"}, {"name", QStringLiteral("Trip%1.gpx").arg(i)},
                                 {"filesize", 100}, {"updatetimems", 1234 + i}});
    const auto inventory = QJsonDocument(QJsonObject{{"allFiles", files}}).toJson();
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory}};
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&cloud)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->show();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    cloud.begin("navigation@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("cloudCategoryNAVIGATION_HISTORY"));
    auto *category = item("cloudCategoryNAVIGATION_HISTORY");
    auto *touch = QTest::createTouchDevice();
    saveScreenshot(window, QStringLiteral("phone-cloud-category-initial.png"));
    const auto before = category->mapToScene(QPointF()).y();
    const QPoint start(8, window->height() * 3 / 4);
    const QPoint end(8, window->height() / 3);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTest::qWait(1000);
    QVERIFY(category->mapToScene(QPointF()).y() < before - 30);
    saveScreenshot(window, QStringLiteral("phone-cloud-category-scrolled.png"));
    revealControl(category);
    const auto point = sceneCenter(category);
    QVERIFY(window->contentItem()->contains(point));
    QVERIFY(!cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    QVERIFY(!cloud.syncCategoryEnabled("SEARCH_HISTORY"));
    saveScreenshot(window, QStringLiteral("phone-cloud-navigation-selected.png"));
    settings.sync();
    QSettings reopened(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudBackup restored(reopened, server.endpoint());
    restored.begin("navigation@example.org", true);
    QVERIFY(restored.syncCategoryEnabled("NAVIGATION_HISTORY"));
}

void MapViewTest::clearsCloudRetryConsentOnSignOut()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    CloudBackup cloud(settings, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"500 Unavailable", "{}"},
        {"200 OK", empty, false, [&cloud] { cloud.signOut(); }},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}
    };
    cloud.setLocalBackup(local);
    cloud.begin("sync@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    cloud.retryPendingUpload();
    QVERIFY(cloud.busy());
    // Let the mock receive the request, then sign out before it sends its reply.
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedOut);
    QCOMPARE(server.requests.size(), 5);
    cloud.begin("sync@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 8); // No upload without fresh review.
}

void MapViewTest::retainsCloudUploadJournalAfterSettingsFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("sync.ini");
    const auto saved = directory.filePath("sync.saved");
    QSettings settings(path, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray uploaded = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    QString key;
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", uploaded, false, [&] {
            QCOMPARE(settings.status(), QSettings::NoError);
            const auto keys = settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
            QCOMPARE(keys.size(), 1);
            key = keys.constFirst().chopped(8);
            QVERIFY(settings.value(key + "/pending").toBool());

            // Block the baseline write after the upload was sent and journaled.
            QVERIFY(QFile::rename(path, saved));
            QVERIFY(QDir().mkdir(path));
        }},
        {"200 OK", uploaded}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(!key.isEmpty());
    QVERIFY2(cloud.error().contains("save cloud sync state"), qPrintable(cloud.error()));
    QVERIFY(settings.value(key + "/pending").toBool());
    QVERIFY(!settings.contains(key + "/hash"));
    QVERIFY(!settings.contains(key + "/remote"));
    QVERIFY(!settings.contains(key + "/info"));

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(saved, path));
}

void MapViewTest::retriesPendingCloudUploadMatchingBaseline()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray first = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray second = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", first},
        {"200 OK", first}, {"200 OK", first},
        {"200 OK", R"({"status":"ok","updatetime":1235})"}, {"200 OK", second}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);

    // Restore the journal state for an interrupted upload after the local
    // contents have returned to the last successfully uploaded version.
    const auto item = local.prepareCloudItem("FAVOURITES", "Trips");
    const auto identity = QCryptographicHash::hash(
        (item.type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto keys = settings.allKeys().filter(QRegularExpression(
        QStringLiteral("/items/%1/hash$").arg(QString::fromLatin1(identity))));
    QCOMPARE(keys.size(), 1);
    const auto key = keys.constFirst().chopped(5);
    settings.setValue(key + "/pending", true);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 6);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 9);
    QCOMPARE(server.requests.at(7).path, QStringLiteral("/userdata/upload-file"));
    QVERIFY(!settings.contains(key + "/pending"));
    QCOMPARE(settings.value(key + "/remote").toLongLong(), qint64(1235));
}

void MapViewTest::reviewsReplacedFavoriteGroupBeforeRetry()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    const auto favoritesPath = directory.filePath("favorites.gpx");
    Favorites favorites(favoritesPath);
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Original", "Trips/North", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips_%_North.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QString email = QStringLiteral("sync@example.org");
    cloud.begin(email, true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);

    const auto digest = [](const QString &text) {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    const auto pending = "cloud/sync/" + digest(email) + "/items/"
        + digest(QStringLiteral("FAVOURITES") + QChar(0) + QStringLiteral("favorites-Trips_%_North.gpx"))
        + "/pending";
    settings.setValue(pending, true);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);

    QVERIFY(favorites.removeGroup("Trips/North"));
    QVERIFY(favorites.add("Replacement", "Trips_%_North", {24.12, 56.95}));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(settings.value(pending).toBool());

    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 7);
    QCOMPARE(server.requests.at(5).path, QStringLiteral("/userdata/upload-file"));
    const auto uploaded = uploadedData(server.requests.at(5), "favorites-Trips_%_North.gpx");
    QVERIFY(uploaded.contains("Replacement"));
    QVERIFY(!uploaded.contains("Original"));
    QVERIFY(!settings.contains(pending));
    Favorites reopened(favoritesPath);
    const auto persisted = PlaceBackup(reopened, tracks).prepareCloudItem("FAVOURITES", "Trips_%_North");
    QVERIFY(persisted.data.contains("Replacement"));
}

void MapViewTest::retriesOnlyReviewedCloudUpload()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Local.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QString email = QStringLiteral("sync@example.org");
    cloud.begin(email, true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);

    const auto digest = [](const QString &text) {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    const auto pendingKey = [&](const QString &group) {
        const auto item = local.prepareCloudItem("FAVOURITES", group);
        return "cloud/sync/" + digest(email) + "/items/" + digest(item.type + QChar(0) + item.name) + "/pending";
    };
    const auto trips = pendingKey("Trips");
    settings.setValue(trips, true);

    // The first retry discovers the interrupted item and asks for review.
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);

    // A different pending item must get its own review, even in the same category.
    QVERIFY(favorites.add("Park", "Local", {24.12, 56.95}));
    const auto localGroup = pendingKey("Local");
    settings.setValue(localGroup, true);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 4);

    QVERIFY(favorites.add("Changed", "Local", {24.13, 56.96}));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(settings.value(localGroup).toBool());

    // Change the newly reviewed snapshot while the retry inventory is in flight.
    server.results[5].beforeSend = [&favorites] {
        QVERIFY(favorites.add("In flight", "Local", {24.14, 56.97}));
    };
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(settings.value(localGroup).toBool());

    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    const auto uploaded = uploadedData(server.requests.at(7), "favorites-Local.gpx");
    QVERIFY(uploaded.contains("Changed"));
    QVERIFY(uploaded.contains("In flight"));
    QVERIFY(!settings.contains(localGroup));
    QVERIFY(settings.value(trips).toBool());
    QVERIFY2(cloud.error().contains("favorites-Trips.gpx"), qPrintable(cloud.error()));
}

void MapViewTest::retainsCloudUploadJournalAfterTruncatedReply()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", true}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.constLast().path, QStringLiteral("/userdata/upload-file"));
    QVERIFY2(cloud.error().contains("Could not reach OsmAnd Cloud"), qPrintable(cloud.error()));
    QCOMPARE(cloud.lastSyncTime(), qint64(0));

    const QSettings stored(settingsPath, QSettings::IniFormat);
    const auto pendingKeys = stored.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
    QCOMPARE(pendingKeys.size(), 1);
    QVERIFY(stored.value(pendingKeys.constFirst()).toBool());
}

void MapViewTest::retainsCloudUploadJournalAfterMalformedError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath("settings.ini");
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234,"error":[]})"},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.lastSyncTime(), qint64(0));
    const QSettings stored(settingsPath, QSettings::IniFormat);
    const auto pendingKeys = stored.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
    QCOMPARE(pendingKeys.size(), 1);
    const auto key = pendingKeys.constFirst().chopped(8);
    QVERIFY(stored.value(key + "/pending").toBool());
    QVERIFY(!stored.contains(key + "/remote"));

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(settings.value(key + "/pending").toBool());
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 8);
    QCOMPARE(server.requests.at(6).path, QStringLiteral("/userdata/upload-file"));
    QVERIFY(!settings.contains(key + "/pending"));
    QCOMPARE(settings.value(key + "/remote").toLongLong(), qint64(1235));
}

void MapViewTest::notifiesCloudHistoryChangesWithoutCountChange()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory search(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
    QSignalSpy changes(&local, &PlaceBackup::cloudItemsChanged);
    QVERIFY(changes.isValid());
    QVERIFY(search.record("Search", "Old", QPointF(24.11, 56.94)));
    QCOMPARE(changes.size(), 1);
    QVERIFY(search.record("Search", "Updated", QPointF(24.11, 56.94)));
    QCOMPARE(search.count(), 1);
    QCOMPARE(changes.size(), 2);
    QVERIFY(navigation.record("Destination", "Old", QPointF(24.12, 56.95)));
    QCOMPARE(changes.size(), 3);
    QVERIFY(navigation.record("Destination", "Updated", QPointF(24.12, 56.95)));
    QCOMPARE(navigation.count(), 1);
    QCOMPARE(changes.size(), 4);
    QVERIFY(local.prepareCloudItem("SEARCH_HISTORY", "search_history.json").data.contains("Updated"));
    QVERIFY(local.prepareCloudItem("NAVIGATION_HISTORY", "navigation_history.json").data.contains("Updated"));
}

void MapViewTest::decodesCloudGzipMembers()
{
    const QByteArray firstPlain(70 * 1024, 'a');
    const QByteArray secondPlain(70 * 1024, 'b');
    const auto first = CloudGpx::encodeGzip(firstPlain);
    const auto second = CloudGpx::encodeGzip(secondPlain);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());
    const auto members = first + second;
    const auto plain = firstPlain + secondPlain;
    const auto limit = plain.size();
    QVERIFY(members.size() < firstPlain.size());
    QCOMPARE(CloudGpx::decodeGzip(first, firstPlain.size()), firstPlain);
    QCOMPARE(CloudGpx::decodeGzip(second, secondPlain.size()), secondPlain);
    QCOMPARE(CloudGpx::decodeGzip(members, limit), plain);
    QVERIFY(CloudGpx::decodeGzip(members, limit - 1).isEmpty());
    QVERIFY(CloudGpx::decodeGzip(members.chopped(1), limit).isEmpty());
    auto corrupt = second;
    corrupt[corrupt.size() - 1] = char(corrupt.at(corrupt.size() - 1) ^ 1);
    QVERIFY(CloudGpx::decodeGzip(first + corrupt, limit).isEmpty());
    QVERIFY(CloudGpx::decodeGzip(members + "junk", limit).isEmpty());
}

void MapViewTest::restoresCloudGpxVersions()
{
    using namespace MapDownloadFixtures;
    QVERIFY(CloudGpx::validPath(QString(251, u'a') + QStringLiteral(".gpx")));
    QVERIFY(!CloudGpx::validPath(QString(252, u'a') + QStringLiteral(".gpx")));
    QVERIFY(CloudGpx::validPath(QString(127, QChar(0x00e9)) + QStringLiteral("/ok.gpx")));
    QVERIFY(!CloudGpx::validPath(QString(128, QChar(0x00e9)) + QStringLiteral("/ok.gpx")));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    const QByteArray trackXml(waypointGroupGpx);
    const auto split = trackXml.size() / 2;
    const auto firstTrackMember = CloudGpx::encodeGzip(trackXml.first(split));
    const auto secondTrackMember = CloudGpx::encodeGzip(trackXml.sliced(split));
    QVERIFY(!firstTrackMember.isEmpty() && !secondTrackMember.isEmpty());
    const auto track = firstTrackMember + secondTrackMember;
    const QByteArray points = archiveBytes({{"favorites.gpx", R"(<gpx version="1.1" creator="test">
        <wpt lat="56.94" lon="24.11"><name>Cloud point</name><type>Cloud</type></wpt></gpx>)"}}, true);
    QVERIFY(!track.isEmpty() && !points.isEmpty());
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
            {"type":"GPX","name":"Folder A/Sub/Lake.gpx","filesize":100,"clienttimems":1600000000000,"updatetimems":1785339600000},
            {"type":"FAVOURITES","name":"favorites.gpx","filesize":100,"updatetimems":1785339600001},
            {"type":"GPX","name":"../escape.gpx","filesize":100,"updatetimems":1785339600002},
            {"type":"GPX","name":"Broken/Missing.gpx","filesize":100,"updatetimems":1785339600003},
            {"type":"GPX","name":"Folder A/Sub/Lake.gpx","filesize":-1,"updatetimems":1785339600004},
            {"type":"GPX","name":")" + QByteArray(252, 'a') + R"(.gpx","filesize":100,"updatetimems":1785339600005},
            {"type":"GPX","name":"NoTime.gpx","filesize":100,"updatetimems":1785339600006},
            {"type":"GPX","name":"InvalidTime.gpx","filesize":100,"clienttimems":"invalid","updatetimems":1785339600007},
            {"type":"PROFILE","name":"profile_car.json","filesize":100,"updatetimems":1785339600008}
        ]})"},
        {"200 OK", track},
        {"200 OK", track},
        {"200 OK", points},
        {"200 OK", track.chopped(1)},
        {"200 OK", track},
        {"200 OK", track}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 9);
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    QSettings peer(settings.fileName(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("unrelated"), QStringLiteral("old"));
    peer.setValue(QStringLiteral("unrelated"), QStringLiteral("newer"));
    peer.setValue(QStringLiteral("addedByPeer"), QStringLiteral("new"));
    const auto profileRow = cloud.files().last().toMap();
    QCOMPARE(profileRow.value(QStringLiteral("type")).toString(), QStringLiteral("PROFILE"));
    QVERIFY(!cloud.canRestore(profileRow));
    cloud.restore(profileRow);
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(settings.value(QStringLiteral("unrelated")).toString(), QStringLiteral("newer"));
    QCOMPARE(settings.value(QStringLiteral("addedByPeer")).toString(), QStringLiteral("new"));
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    QVERIFY(!cloud.canRestore(cloud.files().at(5).toMap()));
    cloud.restore(cloud.files().at(5).toMap());
    QCOMPARE(server.requests.size(), 2);
    QVERIFY(!cloud.canRestore(cloud.files().at(4).toMap()));
    cloud.restore(cloud.files().at(4).toMap());
    QCOMPARE(server.requests.size(), 2);
    auto unknown = cloud.files().first().toMap();
    unknown.insert(QStringLiteral("updated"), 0);
    cloud.restore(unknown);
    QCOMPARE(server.requests.size(), 2);
    const auto restoreStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(tracks.rowCount(), 1);
    QVERIFY(cloud.lastManualRestoreTime() >= restoreStarted);
    QVERIFY(cloud.lastManualRestoreTime() <= QDateTime::currentMSecsSinceEpoch());
    QCOMPARE(tracks.fileName(0), QStringLiteral("Folder A/Sub/Lake.gpx"));
    QCOMPARE(QFileInfo(directory.filePath(QStringLiteral("tracks/Folder A/Sub/Lake.gpx"))).lastModified().toMSecsSinceEpoch(),
             1600000000000LL);
    const auto request = server.requests.at(2);
    QCOMPARE(request.method, QByteArray("GET"));
    QCOMPARE(request.path, QStringLiteral("/userdata/download-file"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Folder A/Sub/Lake.gpx"));
    QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QCOMPARE(request.fields.queryItemValue("autoSync"), QStringLiteral("false"));
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(tracks.rowCount(), 2);
    QVERIFY(tracks.rowForFile(QStringLiteral("Folder A/Sub/Lake (2).gpx")) >= 0);
    QCOMPARE(QFileInfo(directory.filePath(QStringLiteral("tracks/Folder A/Sub/Lake (2).gpx"))).lastModified().toMSecsSinceEpoch(),
             1600000000000LL);
    const auto favoritesRestoreStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.restore(cloud.files().at(1).toMap());
    QTRY_COMPARE(favorites.rowCount(), 1);
    QVERIFY(favorites.groups().contains(QStringLiteral("Cloud")));
    const auto requestsBeforeInvalid = server.requests.size();
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore >= favoritesRestoreStarted);
    cloud.restore(cloud.files().at(2).toMap());
    QCOMPARE(server.requests.size(), requestsBeforeInvalid);
    QCOMPARE(tracks.rowCount(), 2);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
    cloud.restore(cloud.files().at(3).toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!tracks.folders().contains(QStringLiteral("Broken")));
    QCOMPARE(tracks.rowCount(), 2);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
    {
        QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        CloudServer reopenedServer;
        QVERIFY(reopenedServer.listen(QHostAddress::LocalHost));
        reopenedServer.results = {{"200 OK", R"({"id":"34","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"},
                                  {"200 OK", R"({"id":"35","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"}};
        CloudBackup reopened(reopenedSettings, reopenedServer.endpoint());
        reopened.begin(QStringLiteral("TEST@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualRestoreTime(), lastRestore);
        reopened.signOut();
        reopened.begin(QStringLiteral("other@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualRestoreTime(), 0);
    }
    int expectedTracks = 2;
    for (const auto &version : cloud.files().mid(6, 2)) {
        const auto start = QDateTime::currentMSecsSinceEpoch();
        const auto row = version.toMap();
        QVERIFY(!row.contains(QStringLiteral("sourceModified")));
        cloud.restore(row);
        ++expectedTracks;
        QTRY_COMPARE(tracks.rowCount(), expectedTracks);
        QVERIFY(cloud.error().isEmpty());
        const auto modified = QFileInfo(directory.filePath(QStringLiteral("tracks/") + row.value("name").toString()))
                                  .lastModified().toMSecsSinceEpoch();
        QVERIFY(modified >= start - 1000 && modified <= QDateTime::currentMSecsSinceEpoch() + 1000);
    }
}

void MapViewTest::restoresCloudGpxAppearance_data()
{
    QTest::addColumn<int>("trackRow");
    QTest::addColumn<bool>("deletedTrack");
    QTest::addColumn<bool>("deletedInfo");
    QTest::addColumn<QByteArray>("infoStatus");
    QTest::addColumn<QByteArray>("info");
    QTest::addColumn<bool>("styled");
    QTest::addColumn<QVariantMap>("split");
    QTest::addColumn<bool>("partial");
    const QByteArray valid = R"({"type":"GPX","file":"/tracks/Trips/Lake.gpx","subtype":"gpx","color":"#f1234567","width":6})";
    QTest::newRow("current version") << 0 << false << false << QByteArray("200 OK") << valid << true << QVariantMap() << false;
    const auto withSplit = [&](const QByteArray &fields) { return valid.chopped(1) + ',' + fields + '}'; };
    QTest::newRow("distance split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"distance","split_interval":125.5)") << true
        << QVariantMap{{"type", QStringLiteral("distance")}, {"interval", 125.5}} << false;
    QTest::newRow("time split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"time","split_interval":"30")") << true
        << QVariantMap{{"type", QStringLiteral("time")}, {"interval", 30.0}} << false;
    QTest::newRow("split disabled") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"no_split")") << true
        << QVariantMap{{"type", QStringLiteral("no_split")}, {"interval", 0}} << false;
    QTest::newRow("invalid split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"time","split_interval":1.5)") << true << QVariantMap() << true;
    QTest::newRow("historical version") << 1 << false << false << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("deleted track") << 0 << true << false << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("deleted sidecar") << 0 << false << true << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("different path") << 0 << false << false << QByteArray("200 OK")
        << QByteArray(R"({"type":"GPX","file":"/tracks/Other/Lake.gpx","color":"#f1234567"})") << false << QVariantMap() << true;
    QTest::newRow("sidecar download error") << 0 << false << false << QByteArray("404 Not Found")
        << QByteArray("not found") << false << QVariantMap() << true;
    QTest::newRow("invalid JSON") << 0 << false << false << QByteArray("200 OK") << QByteArray("{") << false << QVariantMap() << true;
    QTest::newRow("oversized decoded sidecar") << 0 << false << false << QByteArray("200 OK")
        << QByteArray(CloudGpx::appearanceLimit + 1, ' ') << false << QVariantMap() << true;
}

void MapViewTest::restoresCloudGpxAppearance()
{
    QFETCH(int, trackRow);
    QFETCH(bool, deletedTrack);
    QFETCH(bool, deletedInfo);
    QFETCH(QByteArray, infoStatus);
    QFETCH(QByteArray, info);
    QFETCH(bool, styled);
    QFETCH(QVariantMap, split);
    QFETCH(bool, partial);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const auto trackPath = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(trackPath);
    PlaceBackup local(favorites, tracks);
    auto inventory = QByteArray(R"({"allFiles":[
        {"type":"GPX","name":"Trips/Lake.gpx","filesize":100,"updatetimems":1785339600004},
        {"type":"GPX","name":"Trips/Lake.gpx","filesize":100,"updatetimems":1785339600000},
        {"type":"GPX","name":"Trips/Lake.gpx.info","filesize":100,"updatetimems":1785339600003},
        {"type":"GPX","name":"Trips/Lake.gpx.info","filesize":100,"updatetimems":1785339600005})");
    if (deletedTrack)
        inventory += R"(,{"type":"GPX","name":"Trips/Lake.gpx","filesize":-1,"updatetimems":1785339600006})";
    if (deletedInfo)
        inventory += R"(,{"type":"GPX","name":"Trips/Lake.gpx.info","filesize":-1,"updatetimems":1785339600006})";
    inventory += "]}";

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(waypointGroupGpx)}
    };
    if (!infoStatus.isEmpty())
        server.results.append({infoStatus, CloudGpx::encodeGzip(info)});

    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), (deletedInfo || deletedTrack) ? 5 : 4);
    cloud.restore(cloud.files().at(trackRow).toMap());
    QTRY_COMPARE(tracks.rowCount(), 1);
    QVERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), infoStatus.isEmpty() ? 3 : 4);
    QCOMPARE(cloud.lastManualRestoreTime() > 0, !partial);
    QCOMPARE(cloud.result().contains(QStringLiteral("unavailable")), partial);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/Lake.gpx"));
    if (!infoStatus.isEmpty()) {
        const auto request = server.requests.constLast();
        QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Trips/Lake.gpx.info"));
        QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600005"));
    }
    if (styled) {
        QCOMPARE(tracks.appearance(0).value("color").toString(), QStringLiteral("#f1234567"));
        QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("6"));
        Tracks reopened(trackPath);
        QCOMPARE(reopened.appearance(0), tracks.appearance(0));
        QCOMPARE(reopened.splitOptions(0), split);
    } else {
        QVERIFY(tracks.appearance(0).isEmpty());
    }
    QCOMPARE(tracks.splitOptions(0), split);
}

void MapViewTest::uploadsCloudProfile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks, &profiles);
    const auto profileId = profiles.active();
    const auto archivePath = directory.filePath("profile.osf");
    QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(archivePath)).isEmpty());
    const auto exported = ProfileArchive::read(archivePath);
    QVERIFY(exported.has_value());
    QCOMPARE(exported->size(), 1);
    const auto profile = exported->first();
    QCOMPARE(profile.id, profileId);
    const auto item = local.prepareCloudItem("PROFILE", profileId);
    QVERIFY(!item.data.isEmpty());
    QCOMPARE(item.name, QStringLiteral("profile_%1.json").arg(profile.id));
    QCOMPARE(QJsonDocument::fromJson(item.data).object(), profile.preferences);
    QCOMPARE(QJsonDocument::fromJson(item.info).object(), ProfileArchive::manifestItem(profile));
    QVERIFY(local.prepareCloudItem("PROFILE", "missing-profile").data.isEmpty());
    for (const auto &unsafe : {QStringLiteral("../escape"), QStringLiteral("a/b"),
                              QStringLiteral("a\\b"), QStringLiteral("a.json"), QStringLiteral("")}) {
        auto invalid = profile;
        invalid.id = unsafe;
        QVERIFY(ProfileArchive::manifestItem(invalid).isEmpty());
        QVERIFY(local.prepareCloudItem("PROFILE", unsafe).data.isEmpty());
    }
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.upload("PROFILE", profileId);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("PROFILE"));
    QCOMPARE(uploadedData(server.requests.at(2), item.name.toUtf8()), item.data);
    QCOMPARE(uploadedData(server.requests.at(3), (item.name + ".info").toUtf8()), item.info);
    const auto after = local.prepareCloudItem("PROFILE", profileId);
    QCOMPARE(after.data, item.data);
    QCOMPARE(after.info, item.info);
}

void MapViewTest::cloudNavigationHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    const auto historyPath = directory.filePath("navigation.json");
    SearchHistory navigation(historyPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    SearchHistory search(directory.filePath("search.json"));
    QVERIFY(navigation.record("Cloud destination", {}, QPointF(24.11, 56.94)));
    QVERIFY(search.record("Search entry", {}, QPointF(24.12, 56.95)));
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
    const auto item = local.prepareCloudItem("NAVIGATION_HISTORY", "navigation_history.json");
    QVERIFY(!item.data.isEmpty());
    QVERIFY(item.info.isEmpty());
    QVERIFY(item.data.contains("NAVIGATION"));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":12}]})";
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(item.data)},
        {"200 OK", QByteArray("bad gzip")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":[{"source":"SEARCH"}]})")},
        {"200 OK", CloudGpx::encodeGzip(R"({})")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":null})")},
        {"200 OK", CloudGpx::encodeGzip(item.data)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.files().size(), 1);
    const auto version = cloud.files().first().toMap();
    QVERIFY(cloud.canRestore(version));
    cloud.upload("NAVIGATION_HISTORY", "navigation_history.json");
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
    QCOMPARE(uploadedData(server.requests.at(2), "navigation_history.json"), item.data);
    QVERIFY(navigation.clear());
    QVERIFY(navigation.record("Local destination", {}, QPointF(24.13, 56.96)));
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    cloud.restore(version);
    QTRY_COMPARE(navigation.count(), 2);
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore > 0);
    QCOMPARE(search.count(), 1);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    const auto before = navigation.backupEntries();
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    const auto persisted = historyFile.readAll();
    historyFile.close();
    QSignalSpy resets(&navigation, &QAbstractItemModel::modelReset);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(navigation.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    QVERIFY(QFile::remove(historyPath));
    QVERIFY(QDir().mkdir(historyPath));
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    QCOMPARE(search.count(), 1);
    QVERIFY(cloud.lastManualRestoreTime() >= lastRestore);
}

void MapViewTest::cloudSearchHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto historyPath = directory.filePath(QStringLiteral("history.json"));
    SearchHistory history(historyPath);
    QVERIFY(history.record(QStringLiteral("Local"), QString(), QPointF(24.11, 56.94)));
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&history);
    const auto item = local.prepareCloudItem(QStringLiteral("SEARCH_HISTORY"), QStringLiteral("search_history.json"));
    QVERIFY(!item.data.isEmpty());
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":12}]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":12}]})"},
        {"200 OK", CloudGpx::encodeGzip(item.data)},
        {"200 OK", QByteArray("bad gzip")},
        {"200 OK", CloudGpx::encodeGzip(R"({})")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":null})")}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.upload(QStringLiteral("SEARCH_HISTORY"), QStringLiteral("search_history.json"));
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("SEARCH_HISTORY"));
    QCOMPARE(uploadedData(server.requests.at(2), "search_history.json"), item.data);
    QVERIFY(history.clear());
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(history.count(), 1);
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore > 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(history.count(), 1);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
    const auto before = history.backupEntries();
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    const auto persisted = historyFile.readAll();
    historyFile.close();
    QSignalSpy resets(&history, &QAbstractItemModel::modelReset);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    QCOMPARE(resets.size(), 0);
}

void MapViewTest::cloudSyncProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_CLOUD_RESTART_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_CLOUD_RESTART_DIR"));
        QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        PlaceBackup local(favorites, tracks);
        if (phase == "first") {
            const auto source = directory.filePath("source.gpx");
            QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
            QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
            QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
        } else {
            QCOMPARE(tracks.rowCount(), 1);
            QVERIFY(favorites.groups().contains("Trips"));
        }
        CloudBackup sync(prefs, QUrl(qEnvironmentVariable("OSMLIN_CLOUD_RESTART_ENDPOINT")));
        sync.setLocalBackup(local);
        sync.begin("process-restart@example.org", true);
        QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
        if (phase == "first") {
            sync.setSyncCategoryEnabled("GPX", true);
            sync.setSyncCategoryEnabled("FAVOURITES", true);
            sync.setAutoSync(true);
        } else {
            QVERIFY(sync.autoSync());
            QVERIFY(sync.lastSyncTime() > 0);
        }
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray favorite = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray both = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"source.gpx","filesize":100,"updatetimems":1235}]})";
    fixture.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", favorite}, {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", both},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", both},
        {"200 OK", both}
    };
    for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("OSMLIN_CLOUD_RESTART_PHASE", step);
        environment.insert("OSMLIN_CLOUD_RESTART_DIR", directory.path());
        environment.insert("OSMLIN_CLOUD_RESTART_ENDPOINT", fixture.endpoint().toString());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), {"cloudSyncProcessRestart"});
        QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
        const auto output = child.readAllStandardOutput() + child.readAllStandardError();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }
    QCOMPARE(fixture.requests.size(), 10); // second process only signs in and lists
}

void MapViewTest::schedulesCloudSyncAfterTrackSettings()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QSignalSpy changed(&local, &PlaceBackup::cloudItemsChanged);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"},
                      {"200 OK", R"({"allFiles":[]})"}};
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    QVERIFY(tracks.setSplitOptions(0, "distance", 1000));
    QCOMPARE(changed.size(), 1);
    QVERIFY(!cloud.m_syncTimer.isActive());
    cloud.setAutoSync(true);
    cloud.m_syncTimer.stop();
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    QCOMPARE(changed.size(), 2);
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(cloud.m_syncTimer.interval(), 60000);
    cloud.m_syncTimer.stop();
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    QVERIFY(tracks.setSplitOptions(0, "distance", 1000));
    QVERIFY(tracks.setBatchAppearance({tracks.fileName(0)}, {{"width", "thin"}}));
    QCOMPARE(changed.size(), 2);
    QVERIFY(!cloud.m_syncTimer.isActive());
    QVERIFY(tracks.setBatchAppearance({tracks.fileName(0)},
                                      {{"split", QVariantMap{{"type", "time"}, {"interval", 60}}}}));
    QCOMPARE(changed.size(), 3);
    QVERIFY(cloud.m_syncTimer.isActive());
    cloud.m_syncTimer.stop();
    QVERIFY(!tracks.setSplitOptions(0, "time", 0));
    QCOMPARE(changed.size(), 3);
    const auto selection = directory.filePath("tracks/selection.ini");
    QVERIFY(QFile::remove(selection));
    QVERIFY(QDir().mkdir(selection));
    const auto beforeSplit = tracks.splitOptions(0);
    const auto beforeAppearance = tracks.appearance(0);
    QVERIFY(!tracks.setSplitOptions(0, "time", 120));
    QVERIFY(!tracks.setAppearance(0, "#112233", "bold"));
    QVERIFY(!tracks.setBatchAppearance({tracks.fileName(0)}, {{"width", "bold"}}));
    QCOMPARE(tracks.splitOptions(0), beforeSplit);
    QCOMPARE(tracks.appearance(0), beforeAppearance);
    QCOMPARE(changed.size(), 3);
    QVERIFY(!cloud.m_syncTimer.isActive());
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(tracks.setSplitOptions(0, "time", 120));
    QCOMPARE(changed.size(), 4);
    QVERIFY(cloud.m_syncTimer.isActive());
    Tracks reopened(directory.filePath("tracks"));
    QCOMPARE(reopened.splitOptions(0), tracks.splitOptions(0));
}

void MapViewTest::cloudTrackRestoreDoesNotRepeatSettingsNotification()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})";
    const QByteArray info = R"({"type":"GPX","file":"/tracks/Trip.gpx","color":"#ff0033aa","width":"thin","split_type":"time","split_interval":60})";
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"},
                      {"200 OK", inventory},
                      {"200 OK", CloudGpx::encodeGzip(waypointGroupGpx)},
                      {"200 OK", CloudGpx::encodeGzip(info)}};
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setAutoSync(true);
    cloud.m_syncTimer.stop();
    QSignalSpy changed(&local, &PlaceBackup::cloudItemsChanged);
    QSignalSpy settingsChanged(&tracks, &Tracks::backupSettingsChanged);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("thin"));
    QVERIFY(settingsChanged.size() > 0);
    QCOMPARE(changed.size(), 1); // The new local copy, not its imported metadata.
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(cloud.m_syncTimer.interval(), 60000);
}

void MapViewTest::schedulesCloudSyncSoonAfterLocalChange()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("dev@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_syncTimer.isActive());
    QCOMPARE(cloud.m_syncTimer.interval(), 60 * 60 * 1000);

    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    QCOMPARE(cloud.m_syncTimer.interval(), 60 * 1000);

    cloud.m_syncTimer.start(5000);
    QVERIFY(favorites.add("Second", "Trips", {24.12, 56.95}));
    QCOMPARE(cloud.m_syncTimer.interval(), 5000);

    cloud.setAutoSync(false);
    QVERIFY(favorites.add("Third", "Trips", {24.13, 56.96}));
    QVERIFY(!cloud.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 3);
}

void MapViewTest::stopsCloudSidecarWhenCategoryDisabled()
{
    for (const bool remoteChanged : {false, true}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto source = directory.filePath("Trip.gpx");
        QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
        QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
        QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
        PlaceBackup local(favorites, tracks);
        CloudServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        CloudBackup cloud(settings, server.endpoint());
        cloud.setLocalBackup(local);
        const QByteArray empty = R"({"allFiles":[]})";
        const QByteArray remote = R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234}]})";
        server.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
            {"200 OK", empty},
            {"200 OK", R"({"status":"ok","updatetime":1234})", false,
             [&cloud] { cloud.setSyncCategoryEnabled("GPX", false); }},
            {"200 OK", remoteChanged ? remote : empty}
        };
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        cloud.setSyncCategoryEnabled("GPX", true);
        cloud.setAutoSync(true);
        const auto item = local.prepareCloudItem("GPX", tracks.fileName(0));
        QVERIFY(!item.info.isEmpty());
        const auto key = cloud.syncKey() + "/items/" + QString::fromLatin1(
            QCryptographicHash::hash((item.type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex());
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), 4);
        QVERIFY(cloud.error().contains("category"));
        QVERIFY(settings.value(key + "/pending").toBool());
        QCOMPARE(cloud.lastSyncTime(), 0);
        cloud.setSyncCategoryEnabled("GPX", true);
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), 5);
        QVERIFY(settings.value(key + "/pending").toBool());
        QVERIFY(cloud.error().contains(remoteChanged ? "conflict" : "previous upload"));
    }
}

void MapViewTest::stopsCloudSidecarAfterCategoryReenabled()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setSyncCategoryEnabled("GPX", false);
             cloud.setSyncCategoryEnabled("GPX", true);
         }},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("GPX", true);
    cloud.setAutoSync(true);
    const auto item = local.prepareCloudItem("GPX", tracks.fileName(0));
    QVERIFY(!item.info.isEmpty());
    const auto key = cloud.syncKey() + "/items/" + QString::fromLatin1(
        QCryptographicHash::hash((item.type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(cloud.error().contains("category"));
    QVERIFY(settings.value(key + "/pending").toBool());
    QCOMPARE(cloud.lastSyncTime(), 0);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(cloud.error().contains("previous upload"));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 9);
    QCOMPARE(server.requests.at(7).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(!settings.value(key + "/pending").toBool());
    QVERIFY(cloud.lastSyncTime() > 0);
}

void MapViewTest::stopsCloudSidecarAfterAutoSyncReenabled()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setAutoSync(false);
             cloud.setAutoSync(true);
         }},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("GPX", true);
    cloud.setAutoSync(true);
    const auto item = local.prepareCloudItem("GPX", tracks.fileName(0));
    QVERIFY(!item.info.isEmpty());
    const auto key = cloud.syncKey() + "/items/" + QString::fromLatin1(
        QCryptographicHash::hash((item.type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(cloud.error().contains("stopped"));
    QVERIFY(settings.value(key + "/pending").toBool());
    QCOMPARE(cloud.lastSyncTime(), 0);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(cloud.error().contains("previous upload"));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 9);
    QCOMPARE(server.requests.at(7).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(!settings.value(key + "/pending").toBool());
    QVERIFY(cloud.lastSyncTime() > 0);
}

void MapViewTest::cloudSidecarIgnoresOtherCategoryToggle()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setSyncCategoryEnabled("FAVOURITES", false);
             cloud.setSyncCategoryEnabled("FAVOURITES", true);
         }},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("GPX", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 6);
    QCOMPARE(server.requests.at(4).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(cloud.lastSyncTime() > 0);
}

void MapViewTest::warnsManualCloudUploadMayHaveSucceeded()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"400 Bad Request", R"({"error":{"errorCode":108,"message":"Maximum size of OsmAnd Cloud exceeded 5120 MB. Please contact support in order to investigate possible solutions."}})"},
        {"400 Bad Request", R"({"error":{"errorCode":108,"message":"Maximum size of OsmAnd Cloud exceeded <b>10 GB</b>."}})"},
        {"400 Bad Request", R"({"error":{"errorCode":108}})"}
    };
    server.truncatedResponse = 3;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(cloud.error().contains("may have succeeded"));
    QVERIFY(cloud.error().contains("Review cloud versions"));
    QVERIFY(cloud.result().isEmpty());

    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(cloud.error(), QStringLiteral("The OsmAnd Cloud storage limit of 5120 MB has been reached."));
    QVERIFY(cloud.result().isEmpty());

    for (int requestCount : {5, 6}) {
        cloud.upload("FAVOURITES", "Trips");
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), requestCount);
        QCOMPARE(cloud.error(), QStringLiteral("The OsmAnd Cloud storage limit has been reached."));
        QVERIFY(cloud.result().isEmpty());
    }
}

void MapViewTest::reviewsUnconfirmedManualCloudVersion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("Trip.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok"})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":123})"},
        {"200 OK", R"({"status":"ok","updatetime":0})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":123.5})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":"124"})"},
        {"200 OK", R"({"status":"ok","updatetime":125})"}, {"200 OK", empty}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto name = tracks.fileName(0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.error().contains(QStringLiteral("may have succeeded")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 7);
    QVERIFY(cloud.error().contains(QStringLiteral("appearance")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    QVERIFY(cloud.error().contains(QStringLiteral("may have succeeded")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 12);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.result().contains(name));
    QVERIFY(cloud.lastManualUploadTime() > 0);
}

void MapViewTest::uploadsCloudGpxAndFavoriteGroup()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("River & Hill.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test+token/?&"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"failed"})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"500 Unavailable", R"({})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"status":"ok","updatetime":1785339600005})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600006})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"status":"ok","updatetime":1785339600007})"},
        {"503 Unavailable", R"({})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    QSignalSpy localChanged(&cloud, &CloudBackup::localItemsChanged);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("distance"), 125.5));
    QVERIFY(favorites.add(QStringLiteral("Campsite"), QStringLiteral("Trips/North"), {24.11, 56.94}));
    QVERIFY(favorites.add(QStringLiteral("Other place"), QStringLiteral("Trip south"), {24.12, 56.95}));
    QCOMPARE(cloud.localItems().size(), 3);
    QVERIFY(localChanged.size() >= 3);
    const auto name = tracks.fileName(0);
    cloud.upload(QStringLiteral("GPX"), name);
    QVERIFY(server.requests.isEmpty());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), QStringLiteral("Missing.gpx"));
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 2);

    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.result().isEmpty());

    cloud.upload(QStringLiteral("GPX"), name);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(cloud.error().contains(QStringLiteral("appearance upload could not be confirmed")));
    QVERIFY(cloud.error().contains(QStringLiteral("Review cloud versions")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    QCOMPARE(cloud.files().size(), 3);

    const auto uploadStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.result().contains(name));
    QVERIFY(cloud.lastManualUploadTime() >= uploadStarted);
    QVERIFY(cloud.lastManualUploadTime() <= QDateTime::currentMSecsSinceEpoch());
    {
        QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        CloudServer reopenedServer;
        QVERIFY(reopenedServer.listen(QHostAddress::LocalHost));
        reopenedServer.results = {{"200 OK", R"({"id":"34","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"},
                                  {"200 OK", R"({"id":"35","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"}};
        CloudBackup reopened(reopenedSettings, reopenedServer.endpoint());
        reopened.begin(QStringLiteral("TEST@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualUploadTime(), cloud.lastManualUploadTime());
        reopened.signOut();
        reopened.begin(QStringLiteral("other@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualUploadTime(), 0);
    }
    const auto request = server.requests.at(6);
    QCOMPARE(request.method, QByteArray("POST"));
    QCOMPARE(request.path, QStringLiteral("/userdata/upload-file"));
    QCOMPARE(request.fields.queryItemValue("type"), QStringLiteral("GPX"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), name);
    QCOMPARE(request.fields.queryItemValue("deviceid"), QStringLiteral("33"));
    QCOMPARE(request.fields.queryItemValue("accessToken", QUrl::FullyDecoded), QStringLiteral("test+token/?&"));
    QCOMPARE(request.fields.queryItemValue("autoSync"), QStringLiteral("false"));
    QVERIFY(request.fields.queryItemValue("clienttime").toLongLong() > 0);
    QCOMPARE(uploadedData(request, name.toUtf8()), local.prepareCloudItem("GPX", name).data);
    const auto sidecar = server.requests.at(7);
    const auto infoName = name + QStringLiteral(".info");
    QCOMPARE(sidecar.fields.queryItemValue("name", QUrl::FullyDecoded), infoName);
    const auto metadata = QJsonDocument::fromJson(uploadedData(sidecar, infoName.toUtf8())).object();
    QCOMPARE(metadata.value("file").toString(), QStringLiteral("/tracks/") + name);
    QCOMPARE(metadata.value("color").toString(), QStringLiteral("#0033aa"));
    QCOMPARE(metadata.value("width").toString(), QStringLiteral("thin"));
    QCOMPARE(metadata.value("split_type").toString(), QStringLiteral("distance"));
    QCOMPARE(metadata.value("split_interval").toDouble(), 125.5);

    cloud.upload(QStringLiteral("FAVOURITES"), QStringLiteral("Trips/North"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 11);
    QVERIFY(!cloud.result().isEmpty());
    QVERIFY(!cloud.error().isEmpty()); // The upload succeeded even though refreshing failed.
    QCOMPARE(cloud.files().size(), 3);
    const auto group = server.requests.at(9);
    QCOMPARE(group.fields.queryItemValue("type"), QStringLiteral("FAVOURITES"));
    QCOMPARE(group.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("favorites-Trips_%_North.gpx"));
    const auto data = uploadedData(group, "favorites-Trips_%_North.gpx");
    QVERIFY(data.contains("Campsite"));
    QVERIFY(data.contains("Trips/North"));
    QVERIFY(!data.contains("Other place"));

    // Automatic backup is opt-in and only uploads selected local categories.
    {
        QTemporaryDir syncDir;
        QSettings prefs(syncDir.filePath("sync.ini"), QSettings::IniFormat);
        Favorites syncFavorites(syncDir.filePath("favorites.gpx"));
        Tracks syncTracks(syncDir.filePath("tracks"));
        PlaceBackup syncLocal(syncFavorites, syncTracks);
        QVERIFY(syncFavorites.add("Camp", "Trips", {24.11, 56.94}));
        CloudServer fixture;
        QVERIFY(fixture.listen(QHostAddress::LocalHost));
        const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
        fixture.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"},
            {"200 OK", R"({"allFiles":[]})"},
            {"200 OK", R"({"allFiles":[]})"},
            {"500 Unavailable", "{}"},
            {"200 OK", R"({"allFiles":[]})"},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1236}]})"},
            {"200 OK", R"({"allFiles":[]})"},
            {"200 OK", R"({"status":"ok","updatetime":1234})"},
            {"200 OK", inventory},
            {"200 OK", inventory},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
            {"500 Unavailable", "{}"},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
            {"200 OK", R"({"status":"ok","updatetime":1237})"},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235},{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":110,"updatetimems":1237}]})"}
        };
        CloudBackup sync(prefs, fixture.endpoint());
        sync.setLocalBackup(syncLocal);
        sync.begin("sync@example.org", true);
        QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
        QVERIFY(!sync.autoSync());
        sync.syncNow();
        QCOMPARE(fixture.requests.size(), 2);
        sync.setSyncCategoryEnabled("FAVOURITES", true);
        sync.setAutoSync(true);
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY(!sync.error().isEmpty());
        QCOMPARE(sync.lastSyncTime(), 0);
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY(sync.error().contains("previous upload"));
        sync.retryPendingUpload();
        QTRY_VERIFY(!sync.busy());
        QVERIFY(sync.error().contains("conflict"));
        QCOMPARE(fixture.requests.size(), 6); // changed remote prevents upload
        sync.retryPendingUpload();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        QVERIFY(sync.lastSyncTime() > 0);
        QCOMPARE(fixture.requests.size(), 9);
        QCOMPARE(fixture.requests.at(7).fields.queryItemValue("autoSync"), QStringLiteral("true"));
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QCOMPARE(fixture.requests.size(), 10); // unchanged: no second upload
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QCOMPARE(fixture.requests.size(), 11);
        QVERIFY(sync.error().contains("conflict"));
        QCOMPARE(sync.conflict().value("name").toString(), QStringLiteral("favorites-Trips.gpx"));
        QCOMPARE(sync.conflict().value("remote").toLongLong(), qint64(1235));
        sync.resolveConflictWithLocal();
        QTRY_VERIFY(!sync.busy());
        QVERIFY(!sync.error().isEmpty());
        QVERIFY(!sync.conflict().isEmpty());
        QVERIFY(syncFavorites.rowCount() > 0);
        sync.resolveConflictWithLocal();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        QVERIFY(sync.conflict().isEmpty());
        QCOMPARE(sync.files().size(), 2);
        sync.signOut();
        QVERIFY(!sync.syncCategoryEnabled("GPX"));
    }

    // Reopen real favorites, tracks and settings after successful uploads.
    {
        QTemporaryDir syncDir;
        const auto prefsPath = syncDir.filePath("sync.ini");
        const auto favoritesPath = syncDir.filePath("favorites.gpx");
        const auto tracksPath = syncDir.filePath("tracks");
        QByteArray favoriteExport;
        QByteArray trackExport;
        CloudServer fixture;
        QVERIFY(fixture.listen(QHostAddress::LocalHost));
        const QByteArray empty = R"({"allFiles":[]})";
        const QByteArray favoritesInventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
        const QByteArray bothInventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"River & Hill.gpx","filesize":100,"updatetimems":1235}]})";
        fixture.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
            {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
            {"200 OK", favoritesInventory}, {"200 OK", R"({"status":"ok","updatetime":1235})"},
            {"200 OK", bothInventory},
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", bothInventory},
            {"200 OK", bothInventory},
            {"200 OK", bothInventory}, {"200 OK", R"({"status":"ok","updatetime":1236})"},
            {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1236},{"type":"GPX","name":"River & Hill.gpx","filesize":100,"updatetimems":1235}]})"}
        };
        {
            QSettings prefs(prefsPath, QSettings::IniFormat);
            Favorites storedFavorites(favoritesPath);
            Tracks storedTracks(tracksPath);
            PlaceBackup storedLocal(storedFavorites, storedTracks);
            QVERIFY(storedFavorites.add("Camp", "Trips", {24.11, 56.94}));
            QVERIFY(storedTracks.importGpx(QUrl::fromLocalFile(source)));
            favoriteExport = storedLocal.prepareCloudItem("FAVOURITES", "Trips").data;
            trackExport = storedLocal.prepareCloudItem("GPX", storedTracks.fileName(0)).data;
            CloudBackup sync(prefs, fixture.endpoint());
            sync.setLocalBackup(storedLocal);
            sync.begin("restart@example.org", true);
            QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
            sync.setSyncCategoryEnabled("GPX", true);
            sync.setSyncCategoryEnabled("FAVOURITES", true);
            sync.setAutoSync(true);
            sync.syncNow();
            QTRY_VERIFY(!sync.busy());
            QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
            QCOMPARE(fixture.requests.size(), 7);
            prefs.sync();
            QCOMPARE(prefs.status(), QSettings::NoError);
        }
        {
            QSettings prefs(prefsPath, QSettings::IniFormat);
            Favorites storedFavorites(favoritesPath);
            Tracks storedTracks(tracksPath);
            PlaceBackup storedLocal(storedFavorites, storedTracks);
            CloudBackup sync(prefs, fixture.endpoint());
            sync.setLocalBackup(storedLocal);
            sync.begin("restart@example.org", true);
            QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
            QVERIFY(sync.autoSync());
            QVERIFY(sync.syncCategoryEnabled("GPX"));
            QVERIFY(sync.syncCategoryEnabled("FAVOURITES"));
            QVERIFY(sync.lastSyncTime() > 0);
            QCOMPARE(storedTracks.rowCount(), 1);
            QVERIFY(storedFavorites.groups().contains("Trips"));
            QCOMPARE(storedLocal.prepareCloudItem("FAVOURITES", "Trips").data, favoriteExport);
            QCOMPARE(storedLocal.prepareCloudItem("GPX", storedTracks.fileName(0)).data, trackExport);
            sync.syncNow();
            QTRY_VERIFY(!sync.busy());
            QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
            QCOMPARE(fixture.requests.size(), 10); // inventory only; no duplicate uploads
            QVERIFY(storedFavorites.editGroupAppearance("Trips", "Trips", "#ff123456",
                                                        "camp", "square", true, false));
            const auto changed = storedLocal.prepareCloudItem("FAVOURITES", "Trips").data;
            QVERIFY(changed != favoriteExport);
            QVERIFY(changed.contains("#ff123456"));
            QVERIFY(changed.contains("camp"));
            QVERIFY(changed.contains("square"));
            sync.syncNow();
            QTRY_VERIFY(!sync.busy());
            QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
            QCOMPARE(fixture.requests.size(), 13);
            QCOMPARE(uploadedData(fixture.requests.at(11), "favorites-Trips.gpx"), changed);
            prefs.sync();
            QCOMPARE(prefs.status(), QSettings::NoError);
        }
    }
}
