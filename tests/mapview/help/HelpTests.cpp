#include "help/HelpContent.h"
#include "HelpTest.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "map/MapSession.h"
#include "offline-maps/MapDownloads.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"
#include "settings/InterfaceLocale.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QLineF>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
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
class SwipeObserver final : public QObject
{
public:
    explicit SwipeObserver(QQuickWindow *window)
    {
        window->installEventFilter(this);
    }

    bool completed() const { return m_phase == Released; }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::TouchBegin)
            m_phase = Pressed;
        else if (event->type() == QEvent::TouchUpdate && m_phase == Pressed) {
            const auto &points = static_cast<QTouchEvent *>(event)->points();
            if (points.size() == 1 && points.first().position() != points.first().pressPosition())
                m_phase = Moved;
        } else if (event->type() == QEvent::TouchEnd && m_phase == Moved)
            m_phase = Released;
        else if (event->type() == QEvent::TouchCancel)
            m_phase = Idle;
        return false;
    }

private:
    enum Phase { Idle, Pressed, Moved, Released } m_phase = Idle;
};
}

// Sample two regions of the fixed fixture view: a colored diagonal and
// its neighboring background. The loading grid and stale day frame
// must not satisfy the night signature.
static bool matchesDirectionsMap(const QImage &frame, bool night)
{
    if (frame.size() != QSize(390, 720))
        return false;
    int colored = 0, background = 0;
    for (int y = 260; y < 280; ++y) {
        for (int x = 100; x < 120; ++x) {
            const auto p = frame.pixel(x, y);
            if (qRed(p) > qGreen(p) + 30 && qRed(p) > qBlue(p) + 30
                && (night ? qRed(p) < 190 : qRed(p) > 190))
                ++colored;
        }
    }
    for (int y = 275; y < 305; ++y) {
        for (int x = 180; x < 210; ++x) {
            const auto p = frame.pixel(x, y);
            if (night ? (qRed(p) < 75 && qGreen(p) < 85 && qBlue(p) < 95)
                      : (qRed(p) > 180 && qGreen(p) > 180 && qBlue(p) > 180))
                ++background;
        }
    }
    return colored >= 40 && background >= 300;
}

void HelpTest::opensDirectionsOverRenderedMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    for (const auto palette : {MapView::Day, MapView::Night}) {
        const bool night = palette == MapView::Night;
        map->setPalette(palette);
        QTRY_COMPARE(map->nightColors(), night);
        for (int attempt = 0; attempt < 120 && !matchesDirectionsMap(window->grabWindow(), night); ++attempt)
            QTest::qWait(250);
        saveScreenshot(window, palette == MapView::Day ? QStringLiteral("directions-map-day-settled.png")
                                                       : QStringLiteral("directions-map-night-settled.png"));
        const auto frame = window->grabWindow();
        QVERIFY(matchesDirectionsMap(frame, night));
        if (!night)
            QVERIFY(!matchesDirectionsMap(frame, true));
        auto *route = sceneItem(window->contentItem(), QStringLiteral("compactAction-routeAction"));
        QTRY_VERIFY(route && route->isVisible() && route->isEnabled());
        saveScreenshot(window, palette == MapView::Day ? QStringLiteral("directions-map-day.png")
                                                       : QStringLiteral("directions-map-night.png"));
        const auto point = sceneCenter(route);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        auto *panel = sceneItem(window->contentItem(), QStringLiteral("routePanel"));
        QTRY_VERIFY(panel && panel->isVisible());
        map->routePlanner()->clear();
        QTRY_VERIFY(!panel->isVisible());
        QTRY_VERIFY(route->isVisible() && route->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(matchesDirectionsMap(window->grabWindow(), night), 30000);
    }
}

void HelpTest::wideMapHasOneToolbarAcrossSearch()
{
    QQmlApplicationEngine engine;
    // 1280x720 at 150% scaling, including when Kirigami uses mobile controls.
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 853},
                                           {QStringLiteral("height"), 480}});
    QVERIFY(window);
    auto *page = sceneItem(window->contentItem(), QStringLiteral("mainMapPage"));
    QVERIFY(page && !page->property("compactMapChrome").toBool());
    const auto singleToolbar = [page] {
        auto *bar = page->property("globalToolBarItem").value<QQuickItem *>();
        return bar && bar->isVisible() && bar->height() > 0
            && qAbs(bar->mapToScene(QPointF()).y()) < 1
            && qAbs(page->mapToScene(QPointF()).y() - bar->height()) < 1;
    };
    QTRY_VERIFY(singleToolbar());
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
    const auto search = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchPage")); };
    QTRY_VERIFY(search() && search()->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(search()->mapToScene(QPointF()).y() > 0);
    QVERIFY(QMetaObject::invokeMethod(search(), "closeRequested"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(singleToolbar());
}

void HelpTest::updatesDesktopDrawerIconWithPalette()
{
    const QPalette original = QGuiApplication::palette();
    const auto restore = qScopeGuard([&] { QGuiApplication::setPalette(original); });
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1100},
                                           {QStringLiteral("height"), 800}});
    QVERIFY(window);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && drawer->property("isMenu").toBool());
    auto *helpAction = window->findChild<QObject *>(QStringLiteral("helpAction"));
    QVERIFY(helpAction);
    QCOMPARE(QQmlProperty::read(helpAction, QStringLiteral("icon.name")).toString(),
             QStringLiteral("help-contents"));
    const QVariant helpSource = QQmlProperty::read(helpAction, QStringLiteral("icon.source"));
    QVERIFY(helpSource.isValid());
    QCOMPARE(helpSource.metaType(), QMetaType::fromType<QUrl>());
    QCOMPARE(helpSource.value<QUrl>(), QUrl());
    for (bool dark : {false, true, false}) {
        QPalette palette = original;
        palette.setColor(QPalette::Window, dark ? QColor("#232629") : QColor("#eff0f1"));
        palette.setColor(QPalette::WindowText, dark ? QColor("#eff0f1") : QColor("#232629"));
        QGuiApplication::setPalette(palette);
        const QString icon = dark ? QStringLiteral("/menu-dark.svg") : QStringLiteral("/menu.svg");
        QTRY_VERIFY(QQmlProperty::read(drawer, QStringLiteral("handleClosedIcon.source"))
                        .toUrl().path().endsWith(icon));
    }
}

void HelpTest::offlineMapsDrawerIconMatchesLayout()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path());

    {
        QQmlApplicationEngine engine;
        auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                               {QStringLiteral("width"), 1100}, {QStringLiteral("height"), 800}});
        QVERIFY(window);
        auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
        QVERIFY(drawer && action);
        QTRY_VERIFY(drawer->property("isMenu").toBool());
        QCOMPARE(QQmlProperty::read(action, QStringLiteral("icon.name")).toString(),
                 QStringLiteral("folder-download"));
        QCOMPARE(QQmlProperty::read(action, QStringLiteral("icon.source")).toUrl(), QUrl());
    }

    {
        QQmlApplicationEngine engine;
        auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                               {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        QVERIFY(window);
        auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
        QVERIFY(drawer && action);
        QTRY_VERIFY(!drawer->property("isMenu").toBool());
        QCOMPARE(QQmlProperty::read(action, QStringLiteral("icon.name")).toString(), QString());
        const auto source = QQmlProperty::read(action, QStringLiteral("icon.source")).toUrl().path();
        QVERIFY(source.endsWith(QStringLiteral("/drawer-download-light.svg"))
                || source.endsWith(QStringLiteral("/drawer-download-dark.svg")));
    }
}

void HelpTest::drawerInterceptsMapTouch()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(map && drawer);
    QTRY_VERIFY(!map->mapName().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    QVERIFY(!drawer->property("isMenu").toBool());
    auto *touch = QTest::createTouchDevice();
    const QPoint start(340, 300);
    const QPoint end(340, 420);
    const auto swipe = [&] {
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
    };
    const auto before = map->center();
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    QTRY_VERIFY(content->hasActiveFocus());
    saveScreenshot(window, QStringLiteral("drawer-touch-open.png"));
    {
        SwipeObserver observer(window);
        swipe();
        QVERIFY(observer.completed());
    }
    QTest::qWait(300);
    QCOMPARE(map->center(), before);
    QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QVERIFY(!window->grabWindow().isNull());
    swipe();
    QTRY_VERIFY(map->center() != before);
    saveScreenshot(window, QStringLiteral("drawer-touch-closed.png"));
}

void HelpTest::drawerDismissalDoesNotTapMap_data()
{
    QTest::addColumn<QString>("dismissal");
    QTest::newRow("swipe") << QStringLiteral("swipe");
    QTest::newRow("touch") << QStringLiteral("touch");
    QTest::newRow("escape") << QStringLiteral("escape");
}

static void swipeDrawerOverlay(QQuickWindow *window, QPointingDevice *touch, QPoint outside, QPoint end)
{
    QTest::touchEvent(window, touch).press(0, outside, window);
    QTest::touchEvent(window, touch).move(0, (outside + end) / 2, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
}

static void panAfterDismissal(QQuickWindow *window, QPointingDevice *touch, QPoint outside, QPoint end)
{
    QTest::touchEvent(window, touch).press(0, outside, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(20);
        QTest::touchEvent(window, touch).move(0, outside + (end - outside) * step / 8, window);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
}

void HelpTest::drawerDismissalDoesNotTapMap()
{
    QFETCH(QString, dismissal);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *device = new TestPositionSource;
    MapLocation location(device);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(map && drawer);
    MapSession session(*map, settings, &profiles);
    const QPointF center(24.159547, 56.92607);
    map->restoreMaps({testMap()}, center, 16);
    QTRY_COMPARE(map->zoom(), 16);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    QVERIFY(location.startUpdates());
    device->report(center, 1);
    map->setDistanceByTap(true);
    QVERIFY(map->distanceByTap());
    QVERIFY(!drawer->property("isMenu").toBool());
    auto *touch = QTest::createTouchDevice();
    const QPoint outside(340, 300);
    const QPoint end(340, 420);
    const auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    // Escape used to be checked with an active ruler; establish it without a pan.
    if (dismissal == QStringLiteral("escape")) {
        tap(QPoint(320, 350));
        QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0, 5000);
    }
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    QTRY_VERIFY(drawerContent->hasActiveFocus());
    QVERIFY(outside.x() > drawer->property("width").toReal());
    const auto before = map->center();
    const auto rulerBefore = map->rulerDistance();
    const auto endpointBefore = map->rulerEnd();
    QSignalSpy closed(drawer, SIGNAL(closed()));
    QVERIFY(closed.isValid());
    bool centerMoved = false;
    bool rulerMoved = false;
    QObject swipeObserver;
    if (dismissal == QStringLiteral("swipe")) {
        connect(map, &MapView::viewportChanged, &swipeObserver, [&] {
            centerMoved |= map->center() != before;
        });
        connect(map, &MapView::rulerChanged, &swipeObserver, [&] {
            rulerMoved |= map->rulerEnd() != endpointBefore || map->rulerDistance() != rulerBefore;
        });
        {
            SwipeObserver observer(window);
            swipeDrawerOverlay(window, touch, outside, end);
            QVERIFY(observer.completed());
        }
        // A swipe is not required to dismiss the drawer.
        QTest::qWait(500);
        QCOMPARE(map->center(), before);
        QCOMPARE(map->rulerDistance(), rulerBefore);
        QCOMPARE(map->rulerEnd(), endpointBefore);
        if (drawer->property("visible").toBool())
            QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
    } else if (dismissal == QStringLiteral("touch")) {
        tap(outside);
    } else {
        QTest::keyClick(window, Qt::Key_Escape);
    }
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QCOMPARE(closed.size(), 1);
    // Let a delayed single tap resolve before the negative checks and avoid
    // combining the dismissal or setup tap with the readiness tap.
    if (dismissal != QStringLiteral("swipe"))
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 300);
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    QCOMPARE(map->center(), before);
    QCOMPARE(map->rulerDistance(), rulerBefore);
    QCOMPARE(map->rulerEnd(), endpointBefore);
    if (dismissal == QStringLiteral("swipe")) {
        QVERIFY(!centerMoved);
        QVERIFY(!rulerMoved);
    }

    const QPoint readinessPoint(300, 390);
    tap(readinessPoint);
    // The projected endpoint must correspond to this tap, not a queued
    // dismissal or setup tap at a different location.
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0
                                 && QLineF(map->mapToScene(map->rulerEnd()), readinessPoint).length() < 3,
                             5000);
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    const auto beforeSwipe = map->center();
    panAfterDismissal(window, touch, outside, end);
    QTRY_VERIFY(map->center() != beforeSwipe);
}

void HelpTest::dismissesDrawerOverSearchWithTouch()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *search = item("compactAction-searchAction");
    QVERIFY(search && search->isVisible());
    tap(sceneCenter(search));
    QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
    QVERIFY(layersReady(window));
    auto *query = item("placeQuery");
    tap(sceneCenter(query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *toolbar = stack->property("globalToolBar").value<QObject *>();
    QVERIFY(toolbar);
    auto *anchor = toolbar->property("leftHandleAnchor").value<QQuickItem *>();
    QVERIFY(anchor);
    QTRY_VERIFY(anchor->isVisible() && anchor->width() > 0 && anchor->height() > 0);
    tap(sceneCenter(anchor));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    QTRY_VERIFY(content->hasActiveFocus());
    const QPoint outside(window->width() - 10, window->height() / 2);
    QVERIFY(outside.x() > drawer->property("width").toReal());
    saveScreenshot(window, QStringLiteral("search-drawer-overlay-open.png"));
    tap(outside);
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QVERIFY(query->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("c"));
    saveScreenshot(window, QStringLiteral("search-drawer-overlay-dismissed.png"));
    tap(sceneCenter(query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_A);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("ca"));
}

namespace {
class HelpIndexServer
{
public:
    HelpIndexServer()
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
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
    }

    bool listen() { return server.listen(QHostAddress::LocalHost); }
    void failRefresh() { indexAvailable = false; }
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
    QVERIFY(tapLink(QStringLiteral("Track guide")));
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Saved track instructions.")));
    QTRY_VERIFY(item("helpError")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-help-cached-topic.png"));

    server.failRefresh();
    auto *back = item("helpPage")->findChild<QObject *>(QStringLiteral("helpBack"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("helpArticle")->property("text").toString().contains(QStringLiteral("Map display")));
    auto *page = item("helpPage");
    QVERIFY(page);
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
    QVERIFY(tapLink(QStringLiteral("See details")));
    QTRY_COMPARE(links.size(), 1);
    QTRY_COMPARE(page->property("readerUrl").toString(), base + QStringLiteral("#details"));
    QTRY_VERIFY(viewport->contains(anchorPoint()));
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
