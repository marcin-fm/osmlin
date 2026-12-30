#include "help/HelpContent.h"
#include "HelpTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/InterfaceLocale.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QJSValue>
#include <QFile>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextDocument>
#include <QTouchEvent>
#include <QUrl>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
class SimulatedReply : public QNetworkReply {
public:
    SimulatedReply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    void abort() override { close(); }
    void failOffline() { setError(QNetworkReply::ConnectionRefusedError, QStringLiteral("Offline")); setFinished(true); emit finished(); }
    void finish(const QByteArray &data) {
        body = data;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        setFinished(true);
        emit readyRead();
        emit finished();
    }
    qint64 bytesAvailable() const override { return body.size() + QNetworkReply::bytesAvailable(); }
protected:
    qint64 readData(char *data, qint64 maxlen) override {
        if (body.isEmpty()) return -1;
        const auto count = qMin(maxlen, qint64(body.size()));
        memcpy(data, body.constData(), size_t(count));
        body.remove(0, count);
        return count;
    }
private:
    QByteArray body;
};
class SimulatedNetwork : public QNetworkAccessManager {
public:
    QPointer<SimulatedReply> latest;
    bool holdNext = true;
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
        latest = new SimulatedReply(request, this);
        auto *reply = latest.data();
        if (holdNext) holdNext = false;
        else QTimer::singleShot(0, reply, [reply] { reply->failOffline(); });
        return reply;
    }
};
class HelpIndexServer
{
public:
    HelpIndexServer()
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const auto request = socket->readAll();
                if (holdNext) {
                    holdNext = false;
                    held = socket;
                    QObject::connect(socket, &QTcpSocket::disconnected, &server,
                                     [this] { heldDisconnected = true; });
                    return;
                }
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
    }

    bool listen() { return server.listen(QHostAddress::LocalHost); }
    void failRefresh() { indexAvailable = false; }
    void restoreIndex() { indexAvailable = true; }
    void holdNextReply() { holdNext = true; }
    bool hasHeldReply() const { return held && held->isOpen(); }
    bool heldWasDisconnected() const { return heldDisconnected; }
    void releaseHeldFailure()
    {
        if (held) {
            held->write("HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            held->disconnectFromHost();
        }
    }
    QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    }

    void proxyRequests(HelpContent &content) const
    {
        auto *network = content.findChild<QNetworkAccessManager *>();
        QVERIFY(network);
        network->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), server.serverPort()));
    }

private:
    bool indexAvailable = true;
    bool holdNext = false;
    bool heldDisconnected = false;
    QPointer<QTcpSocket> held;
    QTcpServer server;
};

void checkTranslatedHelp(const QTemporaryDir &directory, const HelpIndexServer &server)
{
    const auto previousLocale = QLocale();
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restoreLocale = qScopeGuard([previousLocale, previousDirection] {
        QLocale::setDefault(previousLocale);
        QGuiApplication::setLayoutDirection(previousDirection);
    });
    const QList<std::tuple<QString, QLocale::Language, Qt::LayoutDirection, QString, QString>> helpTranslations{
        {QStringLiteral("fr"), QLocale::French, Qt::LeftToRight,
         QStringLiteral("Aide"), QStringLiteral("Retour")},
        {QStringLiteral("de"), QLocale::German, Qt::LeftToRight,
         QStringLiteral("Hilfe"), QStringLiteral("Zurück")},
        {QStringLiteral("ar"), QLocale::Arabic, Qt::RightToLeft,
         QString::fromUtf8("مساعدة"), QString::fromUtf8("عودة")},
    };
    for (const auto &[catalog, language, direction, expectedHelp, expectedBack] : helpTranslations) {
        QTranslator translator;
        const QLocale locale = interfaceLocale(catalog, previousLocale);
        QCOMPARE(locale.language(), language);
        QCOMPARE(locale.textDirection(), direction);
        QLocale::setDefault(locale);
        QGuiApplication::setLayoutDirection(locale.textDirection());
        QVERIFY2(translator.load(locale, QStringLiteral("osmlin"), QStringLiteral("_"),
                                 QCoreApplication::applicationDirPath()),
                 qPrintable(QStringLiteral("Could not load %1 translation catalog").arg(catalog)));
        QVERIFY(QCoreApplication::installTranslator(&translator));
        {
            const auto removeTranslator = qScopeGuard([&translator] {
                QCoreApplication::removeTranslator(&translator);
            });
            HelpContent translatedHelp(directory.path(), nullptr, server.url());
            server.proxyRequests(translatedHelp);
            if (QTest::currentTestFailed())
                return;
            QQmlApplicationEngine translatedEngine;
            auto *translatedWindow = loadMainWindow(
                translatedEngine, {{QStringLiteral("width"), 390},
                                   {QStringLiteral("height"), 720},
                                   {QStringLiteral("helpContent"), QVariant::fromValue(&translatedHelp)}});
            QVERIFY(translatedWindow);
            auto *helpAction = translatedWindow->findChild<QObject *>(QStringLiteral("helpAction"));
            QVERIFY(helpAction);
            QVERIFY(QMetaObject::invokeMethod(helpAction, "trigger"));
            auto *translatedPage = translatedWindow->findChild<QObject *>(QStringLiteral("helpPage"));
            QVERIFY(translatedPage);
            auto *translatedBack = translatedPage->findChild<QObject *>(QStringLiteral("helpBack"));
            auto *translatedRefresh = translatedPage->findChild<QObject *>(QStringLiteral("helpRefresh"));
            QVERIFY(translatedBack);
            QVERIFY(translatedRefresh);
            QCOMPARE(translatedPage->property("title").toString(), expectedHelp);
            QCOMPARE(translatedBack->property("text").toString(), expectedBack);
            QCOMPARE(translatedRefresh->property("text").toString(), QStringLiteral("Reload"));
            QCOMPARE(QGuiApplication::layoutDirection(), direction);
        }
    }
}
}

void HelpTest::preservesOfflineIndexError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HelpIndexServer server;
    QVERIFY(server.listen());
    server.failRefresh();
    HelpContent help(directory.path(), nullptr, server.url());
    server.proxyRequests(help);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320},
                                          {QStringLiteral("height"), 530},
                                          {QStringLiteral("helpContent"), QVariant::fromValue(&help)}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("helpAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("helpPage"));
    auto *page = item("helpPage");
    QTRY_VERIFY(!page->property("loading").toBool());
    QTRY_VERIFY(item("helpError")->isVisible() && item("helpRetry")->isVisible());
    const QString indexError = item("helpError")->property("text").toString();
    QVERIFY(!indexError.isEmpty());
    QVERIFY(QMetaObject::invokeMethod(page, "readArticle",
                                     Q_ARG(QVariant, QStringLiteral("https://osmand.net/docs/user/map/")),
                                     Q_ARG(QVariant, QStringLiteral("Map")), Q_ARG(QVariant, false)));
    QTRY_VERIFY(!page->property("loading").toBool());
    QTRY_VERIFY(item("helpError")->isVisible());
    auto *back = page->findChild<QObject *>(QStringLiteral("helpBack"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpError")->isVisible() && item("helpRetry")->isVisible());
    QCOMPARE(item("helpError")->property("text").toString(), indexError);
    auto *query = item("helpSearch");
    QVERIFY(query && query->setProperty("text", QStringLiteral("map")));
    QVERIFY(item("helpError")->isVisible() && item("helpRetry")->isVisible());
    auto *reload = page->findChild<QObject *>(QStringLiteral("helpRefresh"));
    QVERIFY(reload && QMetaObject::invokeMethod(reload, "trigger"));
    QTRY_VERIFY(!page->property("loading").toBool());
    QVERIFY(item("helpError")->isVisible() && item("helpRetry")->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("map"));
    server.restoreIndex();
    // Keep an old request pending until after the replacement succeeds.
    server.holdNextReply();
    QVERIFY(QMetaObject::invokeMethod(page, "load"));
    QTRY_VERIFY(server.hasHeldReply());
    QVERIFY(QMetaObject::invokeMethod(page, "load"));
    QTRY_VERIFY(!page->property("loading").toBool());
    QTRY_VERIFY(server.heldWasDisconnected());
    server.releaseHeldFailure();
    QTest::qWait(300);
    QVERIFY(!item("helpError")->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("map"));
    QTRY_VERIFY(item("helpTopic0") && item("helpTopic0")->isVisible());
    // Cached topics remain searchable after a later refresh fails.
    server.failRefresh();
    QVERIFY(QMetaObject::invokeMethod(reload, "trigger"));
    QTRY_VERIFY(!page->property("loading").toBool());
    QTRY_VERIFY(item("helpError")->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("map"));
    QTRY_VERIFY(item("helpTopic0") && item("helpTopic0")->isVisible());
    server.restoreIndex();
    QVERIFY(QMetaObject::invokeMethod(reload, "trigger"));
    QTRY_VERIFY(!page->property("loading").toBool());
    QTRY_VERIFY(!item("helpError")->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("map"));
}

void HelpTest::preservesHelpPassageAcrossRotation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray url("https://osmand.net/docs/user/map/");
    QByteArray article("<article><h1>Trail map</h1>");
    for (int section = 1; section <= 21; ++section)
        article += "<p>Trail section " + QByteArray::number(section) + "</p>";
    article += "<p><a href='../tracks/'>Read the track guide</a></p></article>";
    QFile file(directory.filePath(QString::fromLatin1(QCryptographicHash::hash(url, QCryptographicHash::Sha256).toHex())));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(article), qint64(article.size()));
    file.close();
    HelpIndexServer server;
    QVERIFY(server.listen());
    server.failRefresh();
    HelpContent help(directory.path(), nullptr, server.url());
    server.proxyRequests(help);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                           {QStringLiteral("helpContent"), QVariant::fromValue(&help)}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("helpAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QQuickItem *helpPage = nullptr;
    QTRY_VERIFY((helpPage = sceneItem(window->contentItem(), QStringLiteral("helpPage"))));
    QVERIFY(QMetaObject::invokeMethod(helpPage, "readArticle", Q_ARG(QVariant, QString::fromLatin1(url)),
                                      Q_ARG(QVariant, QStringLiteral("Trail map")), Q_ARG(QVariant, false)));
    QTRY_VERIFY(helpPage->property("articleCached").toBool());
    QTRY_VERIFY(!helpPage->property("loading").toBool());
    auto *helpList = helpPage->property("flickable").value<QQuickItem *>();
    QVERIFY(helpList);
    window->resize(320, 530);
    QTRY_VERIFY(qAbs(helpList->width() - 320) < 2);
    QTRY_VERIFY(helpPage->property("pendingPosition").isNull());
    QVERIFY(helpList->setProperty("contentY", helpList->property("originY").toReal()
                                  + helpList->property("contentHeight").toReal()
                                  - helpList->height() + helpList->property("bottomMargin").toReal()));
    QTRY_VERIFY(helpList->property("atYEnd").toBool());
    QVariant beforeRotation;
    QVERIFY(QMetaObject::invokeMethod(helpPage, "capturePassage", Q_RETURN_ARG(QVariant, beforeRotation)));
    const int rotationPosition = beforeRotation.value<QJSValue>().property(QStringLiteral("position")).toInt();
    const qreal rotationOffset = beforeRotation.value<QJSValue>().property(QStringLiteral("offset")).toNumber();
    QVERIFY(rotationPosition > 0);
    window->resize(580, 258);
    QVariant rotated;
    QTRY_VERIFY(qAbs(helpList->width() - 580) < 2);
    QTRY_VERIFY(helpPage->property("pendingPosition").isNull());
    QTest::qWait(300);
    QTRY_VERIFY(QMetaObject::invokeMethod(helpPage, "capturePassage", Q_RETURN_ARG(QVariant, rotated))
                && rotated.value<QJSValue>().property(QStringLiteral("position")).toInt() == rotationPosition
                && qAbs(rotated.value<QJSValue>().property(QStringLiteral("offset")).toNumber() - rotationOffset) <= 1);
    window->resize(320, 530);
    QTRY_VERIFY(qAbs(helpList->width() - 320) < 2);
    QTRY_VERIFY(helpPage->property("pendingPosition").isNull());
    QTest::qWait(300);
    QTRY_VERIFY(QMetaObject::invokeMethod(helpPage, "capturePassage", Q_RETURN_ARG(QVariant, rotated))
                && rotated.value<QJSValue>().property(QStringLiteral("position")).toInt() == rotationPosition
                && qAbs(rotated.value<QJSValue>().property(QStringLiteral("offset")).toNumber() - rotationOffset) <= 1);
    QTimer::singleShot(0, window, [window] { window->resize(420, 420); });
    QTimer::singleShot(0, window, [window] { window->resize(480, 350); });
    QTimer::singleShot(0, window, [window] { window->resize(580, 258); });
    QTRY_VERIFY(qAbs(helpList->width() - 580) < 2);
    QTRY_VERIFY(helpPage->property("pendingPosition").isNull());
    QTest::qWait(500);
    QVERIFY(QMetaObject::invokeMethod(helpPage, "capturePassage", Q_RETURN_ARG(QVariant, rotated)));
    QCOMPARE(rotated.value<QJSValue>().property(QStringLiteral("position")).toInt(), rotationPosition);
    QVERIFY(qAbs(rotated.value<QJSValue>().property(QStringLiteral("offset")).toNumber() - rotationOffset) <= 1);
    QVERIFY(helpPage->property("pendingPosition").isNull());
}

void HelpTest::browsesHelpWithTouch()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral("HelpPage\\.qml:.*Binding loop detected.*implicitWidth")));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto cacheArticle = [&directory](const QByteArray &url, const QByteArray &body) {
        const auto key = QCryptographicHash::hash(url, QCryptographicHash::Sha256).toHex();
        QFile file(directory.filePath(QString::fromLatin1(key)));
        return file.open(QIODevice::WriteOnly) && file.write(body) == body.size();
    };
    QVERIFY(cacheArticle("https://osmand.net/docs/user/map/",
                         "<article><h1>Map display</h1><p><a href='../tracks/'>Track guide</a></p>"
                         "<p><a href='#details'>See details</a></p>"
                         + QByteArray("<p>Map instructions</p>").repeated(50)
                         + "<h2><a name='details'>Details</a></h2></article>"));
    QVERIFY(cacheArticle("https://osmand.net/docs/user/tracks/",
                         "<article><h1>Track guide</h1><p>Saved track instructions.</p></article>"));

    HelpIndexServer server;
    QVERIFY(server.listen());
    checkTranslatedHelp(directory, server);
    if (QTest::currentTestFailed())
        return;

    HelpContent help(directory.path(), nullptr, server.url());
    server.proxyRequests(help);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("helpContent"), QVariant::fromValue(&help)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto closeSearchPage = [window](QQuickItem *searchPage) {
        while (searchPage && searchPage->metaObject()->indexOfSignal("closeRequested()") < 0)
            searchPage = searchPage->parentItem();
        if (!searchPage || !QMetaObject::invokeMethod(searchPage, "closeRequested"))
            return false;
        return layersReady(window);
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };

    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    if (qgetenv("OSMLIN_BREEZE_PREVIEW") == "dark")
        QTRY_VERIFY(drawer->property("foreground").value<QColor>().lightness() > 200);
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
    auto *drawerSearch = item("compactDrawerAction-searchAction");
    QTRY_VERIFY(drawerSearch && drawerSearch->isVisible());
    QCOMPARE(drawerSearch->height(), 50.0);
    auto *drawerSearchIcon = item("compactDrawerAction-searchAction-icon");
    auto *drawerSearchLabel = item("compactDrawerAction-searchAction-label");
    QVERIFY(drawerSearchIcon && drawerSearchLabel);
    QTRY_VERIFY(drawerSearchIcon->property("valid").toBool());
    QCOMPARE(drawerSearchIcon->width(), 24.0);
    const auto iconRect = drawerSearchIcon->mapRectToScene(drawerSearchIcon->boundingRect());
    const auto labelRect = drawerSearchLabel->mapRectToScene(drawerSearchLabel->boundingRect());
    QVERIFY(iconRect.right() < labelRect.left() || labelRect.right() < iconRect.left());
    auto *drawerSearchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(drawerSearchAction);
    QCOMPARE(drawerSearch->isEnabled(), drawerSearchAction->property("enabled").toBool());
    QCOMPARE(drawerSearch->isVisible(), drawerSearchAction->property("visible").toBool());
    QVERIFY(drawerSearchAction->setProperty("enabled", false));
    QTRY_VERIFY(!drawerSearch->isEnabled());
    const QPoint disabledRowPoint = sceneCenter(drawerSearch);
    auto *disabledRowDrawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(disabledRowDrawerContent);
    QVERIFY(window->contentItem()->contains(window->contentItem()->mapFromScene(disabledRowPoint)));
    bool reachedDrawerContent = false;
    bool reachedWindowContent = false;
    for (auto *ancestor = drawerSearch; ancestor; ancestor = ancestor->parentItem()) {
        if (ancestor->clip())
            QVERIFY(ancestor->contains(ancestor->mapFromScene(disabledRowPoint)));
        reachedDrawerContent |= ancestor == disabledRowDrawerContent;
        if (ancestor == window->contentItem()) {
            reachedWindowContent = true;
            break;
        }
    }
    QVERIFY(reachedDrawerContent);
    QVERIFY(reachedWindowContent);
    tap(disabledRowPoint);
    QTest::qWait(300);
    QVERIFY(drawer->property("opened").toBool());
    QVERIFY(!item("searchAddress") || !item("searchAddress")->isVisible());
    const QColor drawerForeground = drawer->property("foreground").value<QColor>();
    QVERIFY(drawerForeground.isValid());
    QCOMPARE(drawerSearchIcon->property("color").value<QColor>(), drawerForeground);
    QVERIFY(drawerSearchIcon->property("isMask").toBool());
    QCOMPARE(drawerSearchLabel->property("color").value<QColor>(), drawerForeground);
    QVERIFY(drawerSearchLabel->opacity() >= 0.5 && drawerSearchLabel->opacity() < 1);
    auto *openMapsIcon = item("compactDrawerAction-openMapsAction-icon");
    QVERIFY(openMapsIcon);
    QTRY_VERIFY(openMapsIcon->property("valid").toBool());
    const QColor actionIconColor = drawer->property("actionIconColor").value<QColor>();
    QVERIFY(actionIconColor.isValid());
    QCOMPARE(openMapsIcon->property("color").value<QColor>(), actionIconColor);
    QVERIFY(openMapsIcon->property("isMask").toBool());
    QVERIFY(drawerSearchAction->setProperty("enabled", true));
    QTRY_VERIFY(drawerSearch->isEnabled());
    QCOMPARE(drawerSearchIcon->property("color").value<QColor>(), actionIconColor);
    QVERIFY(drawerSearchAction->setProperty("visible", false));
    QTRY_VERIFY(!drawerSearch->isVisible());
    QVERIFY(drawerSearchAction->setProperty("visible", true));
    QTRY_VERIFY(drawerSearch->isVisible());
    saveScreenshot(window, QStringLiteral("phone-drawer-action-rows.png"));
    drawerSearch->forceActiveFocus();
    QTRY_VERIFY(drawerSearch->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Down);
    auto *drawerRoute = item("compactDrawerAction-routeAction");
    QVERIFY(drawerRoute && !drawerRoute->isEnabled());
    auto *drawerConfigure = item("compactDrawerAction-configureMapAction");
    QTRY_VERIFY(drawerConfigure && drawerConfigure->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(drawerSearch->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(item("searchAddress") && item("searchAddress")->isVisible());
    QVERIFY(closeSearchPage(item("searchAddress")));
    QTRY_VERIFY(compactMenu->isVisible());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    tap(sceneCenter(compactMenu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    drawerSearch = item("compactDrawerAction-searchAction");
    QVERIFY(drawerSearch && drawerSearch->isVisible());
    auto *accessible = QAccessible::queryAccessibleInterface(drawerSearch);
    QVERIFY(accessible);
    auto *actions = accessible->actionInterface();
    QVERIFY(actions);
    QVERIFY(actions->actionNames().contains(QAccessibleActionInterface::pressAction()));
    actions->doAction(QAccessibleActionInterface::pressAction());
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(item("searchAddress") && item("searchAddress")->isVisible());
    QVERIFY(closeSearchPage(item("searchAddress")));
    QTRY_VERIFY(compactMenu->isVisible());
    QTRY_VERIFY(item("compactAction-searchAction")
                 && item("compactAction-searchAction")->isVisible()
                 && item("compactConfigureMap") && item("compactConfigureMap")->isVisible()
                 && item("mapCompass") && item("mapCompass")->isVisible()
                 && item("compactAction-routeAction") && item("compactAction-routeAction")->isVisible());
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
    QVERIFY(layersReady(window));
    // With a page open Kirigami shows the toolbar button, not the floating drawer handle.
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *toolbar = stack->property("globalToolBar").value<QObject *>();
    QVERIFY(toolbar);
    auto *anchor = toolbar->property("leftHandleAnchor").value<QQuickItem *>();
    QVERIFY(anchor);
    QTRY_VERIFY(anchor->isVisible() && anchor->width() > 0 && anchor->height() > 0);
    QTRY_VERIFY(window->contentItem()->boundingRect().contains(sceneCenter(anchor)));
    QTRY_VERIFY(sceneCenter(anchor).y() < item("searchAddress")->mapToScene(QPointF()).y());
    saveScreenshot(window, QStringLiteral("phone-search-drawer-affordance.png"));
    tap(sceneCenter(anchor));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(item("searchAddress")->mapToScene(QPointF()).y() > 0);
    QVERIFY(closeSearchPage(item("searchAddress")));
    QTRY_VERIFY(compactMenu->isVisible());
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction);
    QTRY_VERIFY(searchAction->property("enabled").toBool());
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QTRY_VERIFY(!drawer->property("handleVisible").toBool());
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
    saveScreenshot(window, QStringLiteral("phone-drawer-overlay-ltr-open.png"));
    const QPoint ltrOverlayPoint(window->width() - 10, window->height() / 2);
    QVERIFY(ltrOverlayPoint.x() > drawer->property("width").toReal());
    tap(ltrOverlayPoint);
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
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QCOMPARE(map->center(), originalCenter);
    const auto direction = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([direction] { QGuiApplication::setLayoutDirection(direction); });
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QTRY_VERIFY(compactMenu->isVisible()
                && compactMenu->isEnabled() && sceneCenter(compactMenu).x() > window->width() / 2
                && sceneCenter(compass).x() > window->width() / 2
                && sceneCenter(compass).y() > sceneCenter(compactConfigure).y());
    saveScreenshot(window, QStringLiteral("rtl-map-chrome.png"));
    tap(sceneCenter(compactMenu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QVERIFY(drawer->property("position").isValid());
    QSignalSpy drawerClosed(drawer, SIGNAL(closed()));
    QVERIFY(drawerClosed.isValid());
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_COMPARE(drawerClosed.size(), 1);
    QVERIFY(!drawer->property("opened").toBool());
    QCOMPARE(drawer->property("position").toReal(), 0.0);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_COMPARE(drawer->property("position").toReal(), 1.0);
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    saveScreenshot(window, QStringLiteral("phone-drawer-overlay-rtl-open.png"));
    const QPoint rtlOverlayPoint(10, window->height() / 2);
    QVERIFY(rtlOverlayPoint.x() < window->width() - drawer->property("width").toReal());
    tap(rtlOverlayPoint);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QGuiApplication::setLayoutDirection(direction);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *helpAction = window->findChild<QObject *>(QStringLiteral("helpAction"));
    QVERIFY(helpAction);
    const auto findAction = [](auto &&find, QQuickItem *parent, const char *key, QObject *action) -> QQuickItem * {
        if (parent->property(key).value<QObject *>() == action
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child, key, action))
                return match;
        }
        return nullptr;
    };
    QQuickItem *helpEntry = nullptr;
    QTRY_VERIFY((helpEntry = findAction(findAction, drawerContent, "tAction", helpAction)));
    revealControl(helpEntry);
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(helpEntry)));
    saveScreenshot(window, QStringLiteral("phone-drawer-help-icon.png"));
    tap(sceneCenter(helpEntry));
    QTRY_VERIFY(!drawer->property("opened").toBool());

    QTRY_VERIFY(item("helpTopic0") && item("helpTopic0")->isVisible());
    QVERIFY(layersReady(window));
    auto *helpPage = item("helpPage");
    QVERIFY(helpPage);
    auto *helpList = helpPage->property("flickable").value<QQuickItem *>();
    QVERIFY(helpList);
    auto *helpFooter = helpList->property("footerItem").value<QQuickItem *>();
    QVERIFY(helpFooter);
    QTRY_VERIFY(helpFooter->isVisible() && helpFooter->height() > 0);
    tap(sceneCenter(item("helpTopic0")));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Map display"));
    QTRY_VERIFY(!helpFooter->isVisible());
    QTRY_COMPARE(helpFooter->height(), 0.0);
    auto *helpBack = helpPage->findChild<QObject *>(QStringLiteral("helpBack"));
    QVERIFY(helpBack && QMetaObject::invokeMethod(helpBack, "trigger"));
    QTRY_VERIFY(helpFooter->isVisible() && helpFooter->height() > 0);
    tap(sceneCenter(item("helpTopic0")));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Map display"));
    QTRY_COMPARE(helpFooter->height(), 0.0);
    auto *query = item("helpSearch");
    QVERIFY(query && query->setProperty("text", QStringLiteral("track")));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Track guide"));
    QVERIFY(query->setProperty("text", QString()));
    QTRY_COMPARE(item("helpTopic0")->property("text").toString(), QStringLiteral("Map display"));
    tap(sceneCenter(item("helpTopic0")));
    QTRY_VERIFY(item("helpArticle") && item("helpArticle")->isVisible());
    QTRY_COMPARE(helpFooter->height(), 0.0);
    QTRY_VERIFY(item("helpError")->isVisible());
    QVERIFY(item("helpPage")->property("articleCached").toBool());

    const auto tapLink = [&](const QString &label) {
        auto *article = item("helpArticle");
        if (!article || !article->isVisible())
            return false;
        auto *document = article->property("textDocument").value<QQuickTextDocument *>();
        if (!document || !document->textDocument())
            return false;
        const auto link = document->textDocument()->find(label);
        QRectF position;
        if (link.isNull() || !QMetaObject::invokeMethod(article, "positionToRectangle",
                Q_RETURN_ARG(QRectF, position), Q_ARG(int, link.selectionStart() + 2)))
            return false;
        const auto point = article->mapToScene(position.center()).toPoint();
        if (!window->contentItem()->contains(point))
            return false;
        tap(point);
        return !QTest::currentTestFailed();
    };
    QVariant savedPassage;
    QVERIFY(QMetaObject::invokeMethod(helpPage, "capturePassage", Q_RETURN_ARG(QVariant, savedPassage)));
    const auto savedPosition = savedPassage.value<QJSValue>().property(QStringLiteral("position")).toInt();
    const auto savedOffset = savedPassage.value<QJSValue>().property(QStringLiteral("offset")).toNumber();
    QVERIFY(tapLink(QStringLiteral("Track guide")));
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Saved track instructions.")));
    QTRY_COMPARE(helpFooter->height(), 0.0);
    QTRY_VERIFY(item("helpError")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-help-cached-topic.png"));

    server.failRefresh();
    auto *back = item("helpPage")->findChild<QObject *>(QStringLiteral("helpBack"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Map display")));
    auto *page = item("helpPage");
    QVERIFY(page);
    QTRY_VERIFY(!page->property("loading").toBool());
    QVariant restoredPassage;
    QTRY_VERIFY(QMetaObject::invokeMethod(page, "capturePassage", Q_RETURN_ARG(QVariant, restoredPassage))
                && restoredPassage.value<QJSValue>().property(QStringLiteral("position")).toInt() == savedPosition
                && qAbs(restoredPassage.value<QJSValue>().property(QStringLiteral("offset")).toNumber() - savedOffset) <= 1);
    const auto base = QStringLiteral("https://osmand.net/docs/user/map/");
    QCOMPARE(page->property("readerUrl").toString(), base);
    QTRY_VERIFY(!page->property("loading").toBool());
    auto *article = item("helpArticle");
    const int detailsPosition = HelpContent::anchorPosition(article->property("text").toString(), QStringLiteral("details"));
    QVERIFY(detailsPosition > 0);
    QSignalSpy frames(window, &QQuickWindow::frameSwapped);
    window->update();
    QVERIFY(frames.wait());
    QRectF target;
    QVERIFY(QMetaObject::invokeMethod(article, "positionToRectangle", Q_RETURN_ARG(QRectF, target), Q_ARG(int, detailsPosition)));
    auto *viewport = page->property("flickable").value<QQuickItem *>();
    QVERIFY(viewport && viewport->isAncestorOf(article));
    const auto anchorPoint = [&] { return article->mapToItem(viewport, target.center()); };
    QVERIFY(anchorPoint().y() > viewport->height());
    QSignalSpy links(article, SIGNAL(linkActivated(QString)));
    QVERIFY(links.isValid());
    auto *simulated = new SimulatedNetwork;
    help.cancel();
    delete help.m_network;
    help.m_network = simulated;
    simulated->setParent(&help);
    QVERIFY(QMetaObject::invokeMethod(page, "readArticle", Q_ARG(QVariant, base), Q_ARG(QVariant, QStringLiteral("Map display")), Q_ARG(QVariant, false)));
    QTRY_VERIFY(simulated->latest && simulated->latest->isOpen());
    QCOMPARE(simulated->latest->url(), QUrl(base));
    QVERIFY(page->property("articleCached").toBool());
    QVERIFY(article->property("text").toString().contains(QStringLiteral("Map display")));
    QVERIFY(tapLink(QStringLiteral("See details")));
    QTRY_COMPARE(links.size(), 1);
    QTRY_COMPARE(page->property("readerUrl").toString(), base + QStringLiteral("#details"));
    QTRY_VERIFY(viewport->contains(anchorPoint()));
    QTRY_VERIFY(simulated->latest && simulated->latest->isOpen());
    QCOMPARE(simulated->latest->url(), QUrl(base));
    // A real scrollbar drag while the marked response is still held.
    QVERIFY(simulated->latest && simulated->latest->isOpen());
    QVERIFY(page->property("loading").toBool());
    auto *guard = page->findChild<QObject *>(QStringLiteral("helpScrollPositionGuard"));
    QVERIFY(guard);
    auto *bar = qobject_cast<QQuickItem *>(guard->property("target").value<QObject *>());
    QVERIFY(bar && bar->isVisible());
    const QPoint start = bar->mapToScene(QPointF(bar->width() / 2, bar->height() * (bar->property("position").toReal() + bar->property("size").toReal() / 2))).toPoint();
    qInfo() << "BAR_BEFORE" << bar->mapToScene(QPointF(0,0)) << bar->size() << bar->property("position") << bar->property("size") << "start" << start << "anchor" << anchorPoint() << "contentY" << viewport->property("contentY");
    QSignalSpy pressed(bar, SIGNAL(pressedChanged()));
    auto drag = QTest::touchEvent(window, touch, false);
    drag.press(0, start, window).commit();
    QTest::qWait(100);
    qInfo() << "BAR_PRESS" << bar->property("pressed") << "signals" << pressed.size();
    for (int step = 1; step <= 20; ++step) {
        drag.move(0, start - QPoint(0, step * 10), window).commit();
        QTest::qWait(12);
    }
    drag.release(0, start - QPoint(0, 200), window).commit();
    QTest::qWait(500);
    QVERIFY(simulated->latest && simulated->latest->isOpen());
    qInfo() << "BAR_AFTER" << bar->property("position") << bar->property("size") << "pressedSignals" << pressed.size() << "anchor" << anchorPoint() << "contentY" << viewport->property("contentY");
    QVERIFY(pressed.size() >= 2);
    QVERIFY(!viewport->contains(anchorPoint()));
    QVariant before;
    QVERIFY(QMetaObject::invokeMethod(page, "capturePassage", Q_RETURN_ARG(QVariant, before)));
    qInfo() << "HELD_BEFORE" << page->property("readerUrl") << simulated->latest->url()
            << before.value<QJSValue>().property("position").toInt()
            << before.value<QJSValue>().property("offset").toNumber() << anchorPoint();
    const QJSValue beforeJs = before.value<QJSValue>();
    const QString beforeContext = beforeJs.property("context").toString();
    const QString beforeOriginal = beforeJs.property("original").toString();
    const int beforeAnchor = HelpContent::anchorPosition(article->property("text").toString(), QStringLiteral("details"));
    qInfo() << "IDENTITY_BEFORE anchor" << beforeAnchor << "context" << beforeContext << "occurrences" << beforeOriginal.count(beforeContext);
    QSignalSpy liveSignals(&help, &HelpContent::articleReady);
    const QByteArray marked = "<article>" + article->property("text").toString().toUtf8()
                              + "<p>Fresh response marker</p></article>";
    simulated->latest->finish(marked);
    QTRY_COMPARE(liveSignals.size(), 1);
    QCOMPARE(liveSignals.at(0).at(0).toUrl(), QUrl(base));
    QCOMPARE(liveSignals.at(0).at(2).toBool(), false);
    QVERIFY(!article->property("text").toString().contains(QStringLiteral("Fresh response marker")));
    QTest::qWait(500);
    QVariant after;
    QVERIFY(QMetaObject::invokeMethod(page, "capturePassage", Q_RETURN_ARG(QVariant, after)));
    const int refreshedAnchor = HelpContent::anchorPosition(article->property("text").toString(), QStringLiteral("details"));
    QVERIFY(refreshedAnchor > 0);
    QVERIFY(QMetaObject::invokeMethod(article, "positionToRectangle", Q_RETURN_ARG(QRectF, target), Q_ARG(int, refreshedAnchor)));
    const QString afterOriginal = after.value<QJSValue>().property("original").toString();
    qInfo() << "IDENTITY_AFTER anchor" << refreshedAnchor << "oldContextOccurrences" << afterOriginal.count(beforeContext)
            << "oldAroundAnchor" << beforeOriginal.mid(qMax(0,beforeAnchor-35),70)
            << "newAroundAnchor" << afterOriginal.mid(qMax(0,refreshedAnchor-35),70);
    qInfo() << "HELD_AFTER" << page->property("readerUrl") << "anchorPosition" << refreshedAnchor
            << "passage" << after.value<QJSValue>().property("position").toInt()
            << after.value<QJSValue>().property("offset").toNumber() << "anchor" << anchorPoint()
            << "viewport" << viewport->boundingRect();
    QVERIFY(!viewport->contains(anchorPoint()));
    QCOMPARE(after.value<QJSValue>().property("position").toInt(), before.value<QJSValue>().property("position").toInt());
    const auto history = [&] { return engine.newQObject(page).property(QStringLiteral("history")).toVariant().toList(); };
    QCOMPARE(history().size(), 1);
    QCOMPARE(history().first().toMap().value(QStringLiteral("url")).toString(), base);
    QQuickItem *backButton = nullptr;
    QTRY_VERIFY((backButton = findAction(findAction, window->contentItem(), "action", back))
                && backButton->isEnabled() && window->contentItem()->contains(sceneCenter(backButton)));
    tap(sceneCenter(backButton));
    QTRY_COMPARE(page->property("readerUrl").toString(), base);
    QVERIFY(history().isEmpty());
    QTRY_VERIFY(!page->property("loading").toBool());
    QVERIFY(page->property("articleCached").toBool());
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Map display")));
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpSearch")->isVisible());
    auto *reload = item("helpPage")->findChild<QObject *>(QStringLiteral("helpRefresh"));
    QVERIFY(reload && QMetaObject::invokeMethod(reload, "trigger"));
    QTRY_VERIFY(item("helpError")->isVisible());
    QVERIFY(item("helpPage")->property("indexCached").toBool());
    QVERIFY(item("helpTopic0")->isVisible());

    // Return to the root and exercise an action in the catalog footer.
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    auto *reportIssue = item("helpReportIssue");
    QTRY_VERIFY(reportIssue && reportIssue->isVisible());
    revealControl(reportIssue);
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(reportIssue)));
    tap(sceneCenter(reportIssue));
    auto *externalDialog = window->findChild<QObject *>(QStringLiteral("helpExternalDialog"));
    QTRY_VERIFY(externalDialog && externalDialog->property("visible").toBool());
    QCOMPARE(item("helpPage")->property("pendingExternal").toString(),
             QStringLiteral("https://github.com/osmandapp/OsmAnd/issues"));
    const auto longUrl = QStringLiteral("https://example.org/") + QString(160, u'x');
    QVERIFY(page->setProperty("pendingExternal", longUrl));
    auto *url = item("helpExternalUrl");
    QVERIFY(url);
    const auto fits = [&] {
        return url->isVisible() && url->property("text").toString() == longUrl
            && url->property("lineCount").toInt() > 1
            && url->property("contentWidth").toReal() <= url->width() + 1
            && url->property("contentHeight").toReal() <= url->height() + 1
            && window->contentItem()->boundingRect().contains(url->mapRectToScene(url->boundingRect()));
    };
    QTRY_VERIFY(fits());
    if (!qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_KIOSK")) {
        const auto phoneWidth = url->width();
        window->resize(1000, 720);
        QTRY_VERIFY(url->width() > phoneWidth && fits());
    }
}
