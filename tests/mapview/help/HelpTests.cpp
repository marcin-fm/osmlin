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

#include <QGuiApplication>
#include <QLineF>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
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
