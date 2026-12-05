#include "help/HelpContent.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"

#include <QCryptographicHash>
#include <QFile>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QQmlApplicationEngine>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextDocument>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::browsesHelpWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto cacheArticle = [&directory](const QByteArray &url, const QByteArray &body) {
        const auto key = QCryptographicHash::hash(url, QCryptographicHash::Sha256).toHex();
        QFile file(directory.filePath(QString::fromLatin1(key)));
        return file.open(QIODevice::WriteOnly) && file.write(body) == body.size();
    };
    QVERIFY(cacheArticle("https://osmand.net/docs/user/map/",
                         "<article><h1>Map display</h1><p><a href='../tracks/'>Track guide</a></p></article>"));
    QVERIFY(cacheArticle("https://osmand.net/docs/user/tracks/",
                         "<article><h1>Track guide</h1><p>Saved track instructions.</p></article>"));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    bool indexAvailable = true;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            const auto request = socket->readAll();
            const bool serveIndex = indexAvailable && request.startsWith("GET ");
            const QByteArray body = serveIndex
                ? R"({"articles":[{"level":2,"label":"Maps","url":"/docs/user/maps/"},{"level":3,"label":"Map display","url":"/docs/user/map/"},{"level":2,"label":"Track guide","url":"/docs/user/tracks/"}]})"
                : QByteArray();
            socket->write(QByteArray(serveIndex ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 503 Unavailable\r\n")
                          + "Content-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });

    const QUrl indexUrl(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    HelpContent help(directory.path(), nullptr, indexUrl);
    auto *network = help.findChild<QNetworkAccessManager *>();
    QVERIFY(network);
    network->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), server.serverPort()));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("helpContent"), QVariant::fromValue(&help)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };

    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    auto *mapPage = item("mainMapPage");
    QVERIFY(mapPage);
    QCOMPARE(mapPage->property("title").toString(), QString());
    QTRY_VERIFY(mapPage->mapToScene(QPointF()).y() < 1.0);
    auto *compactMenu = item("compactMapMenu");
    QVERIFY(compactMenu && compactMenu->isVisible());
    QTRY_VERIFY(!drawer->property("handleVisible").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-menu-single.png"));
    QVERIFY(compactMenu->width() >= 48 && compactMenu->height() >= 48);
    tap(sceneCenter(compactMenu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_VERIFY(drawer->property("handleVisible").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTest::qWait(500);
    auto *compactSearch = item("compactAction-searchAction");
    QVERIFY(compactSearch && compactSearch->isVisible());
    QVERIFY(compactSearch->width() >= 48 && compactSearch->height() >= 48);
    auto *compactConfigure = item("compactConfigureMap");
    auto *compass = item("mapCompass");
    auto *compactRoute = item("compactAction-routeAction");
    QVERIFY(compactConfigure && compactConfigure->isVisible());
    QVERIFY(compass && compass->isVisible());
    QVERIFY(sceneCenter(compass).x() < window->width() / 2);
    QVERIFY(compactRoute && compactRoute->isVisible());
    QVERIFY(sceneCenter(compactConfigure).y() < sceneCenter(compass).y());
    QVERIFY(sceneCenter(compactSearch).x() > sceneCenter(compactConfigure).x());
    QVERIFY(sceneCenter(compactRoute).x() > sceneCenter(compactMenu).x());
    QVERIFY(sceneCenter(compactRoute).y() > window->height() / 2);
    tap(sceneCenter(compactSearch));
    QTRY_VERIFY(item("searchAddress") && item("searchAddress")->isVisible());
    QTRY_VERIFY(item("searchAddress")->mapToScene(QPointF()).x() < window->width());
    QTRY_VERIFY(item("searchAddress")->mapToScene(QPointF()).y() > 0);
    QTRY_VERIFY(drawer->property("handleVisible").toBool());
    QTest::qWait(700);
    saveScreenshot(window, QStringLiteral("phone-search-drawer-affordance.png"));
    tap(QPoint(20, 20));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(item("searchAddress")->mapToScene(QPointF()).y() > 0);
    auto *searchPage = item("searchAddress");
    while (searchPage && searchPage->metaObject()->indexOfSignal("closeRequested()") < 0)
        searchPage = searchPage->parentItem();
    QVERIFY(searchPage && QMetaObject::invokeMethod(searchPage, "closeRequested"));
    QTRY_VERIFY(compactMenu->isVisible());
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction);
    QTRY_VERIFY(searchAction->property("enabled").toBool());
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QTRY_VERIFY(!drawer->property("handleVisible").toBool());
    QTest::qWait(700);
    if (!qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_KIOSK")) {
        window->resize(1000, 720);
        QTRY_VERIFY(!compactMenu->isVisible());
        QCOMPARE(mapPage->property("title").toString(), QString());
        saveScreenshot(window, QStringLiteral("desktop-map-chrome.png"));
        window->resize(390, 720);
        QTRY_VERIFY(compactMenu->isVisible());
    }
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto previousPalette = map->palette();
    map->setPalette(MapView::Night);
    QTRY_VERIFY(map->nightColors());
    QVERIFY(compactMenu->isVisible());
    QVERIFY(compactSearch->isVisible());
    QVERIFY(compass->isVisible());
    saveScreenshot(window, QStringLiteral("phone-map-night-controls.png"));
    tap(sceneCenter(compactMenu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    map->setPalette(previousPalette);
    const auto originalCenter = map->center();
    QVERIFY(!drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QCOMPARE(drawer->property("width").toReal(), 280.0);
    tap(QPoint(window->width() - 10, window->height() / 2));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *drawerFocus = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerFocus);
    QTRY_VERIFY(drawerFocus->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QCOMPARE(map->center(), originalCenter);
    const auto direction = QGuiApplication::layoutDirection();
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QTRY_VERIFY(compactMenu->isVisible());
    QTRY_VERIFY(sceneCenter(compass).x() > window->width() / 2);
    QVERIFY(sceneCenter(compass).y() > sceneCenter(compactConfigure).y());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("rtl-map-chrome.png"));
    tap(sceneCenter(compactMenu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTest::qWait(500);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    tap(QPoint(10, window->height() / 2));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QGuiApplication::setLayoutDirection(direction);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *helpAction = window->findChild<QObject *>(QStringLiteral("helpAction"));
    QVERIFY(helpAction);
    const auto findHelp = [helpAction](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == helpAction
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findHelp(findHelp, drawerContent));
    auto *helpEntry = findHelp(findHelp, drawerContent);
    revealControl(helpEntry);
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(helpEntry)));
    saveScreenshot(window, QStringLiteral("phone-drawer-help-icon.png"));
    tap(sceneCenter(helpEntry));
    QTRY_VERIFY(!drawer->property("opened").toBool());

    QTRY_VERIFY(item("helpTopic0") && item("helpTopic0")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("helpTopic0")));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Map display"));
    auto *query = item("helpSearch");
    QVERIFY(query && query->setProperty("text", QStringLiteral("track")));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Track guide"));
    QVERIFY(query->setProperty("text", QString()));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Map display"));
    tap(sceneCenter(item("helpTopic0")));
    QTRY_VERIFY(item("helpArticle") && item("helpArticle")->isVisible());
    QTRY_VERIFY(item("helpError")->isVisible());
    QVERIFY(item("helpPage")->property("articleCached").toBool());

    auto *article = item("helpArticle");
    auto *document = article->property("textDocument").value<QQuickTextDocument *>();
    QVERIFY(document);
    const auto link = document->textDocument()->find(QStringLiteral("Track guide"));
    QVERIFY(!link.isNull());
    QRectF linkPosition;
    QVERIFY(QMetaObject::invokeMethod(article, "positionToRectangle", Q_RETURN_ARG(QRectF, linkPosition),
                                      Q_ARG(int, link.selectionStart() + 2)));
    tap(article->mapToScene(linkPosition.center()).toPoint());
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Saved track instructions.")));
    QTRY_VERIFY(item("helpError")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-help-cached-topic.png"));

    indexAvailable = false;
    auto *back = item("helpPage")->findChild<QObject *>(QStringLiteral("helpBack"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Map display")));
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpSearch")->isVisible());
    auto *reload = item("helpPage")->findChild<QObject *>(QStringLiteral("helpRefresh"));
    QVERIFY(reload && QMetaObject::invokeMethod(reload, "trigger"));
    QTRY_VERIFY(item("helpError")->isVisible());
    QVERIFY(item("helpPage")->property("indexCached").toBool());
    QVERIFY(item("helpTopic0")->isVisible());
}
