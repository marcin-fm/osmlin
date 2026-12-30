#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SavedPlaceSelectionTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/places/FavoriteAccessibility.h"
#include "map/MapView.h"
#include "places/Favorites.h"
#include "location/MapLocation.h"
#include "search/NavigationHistoryRecorder.h"
#include "tracks/Tracks.h"

#include <QByteArray>
#include <QAccessible>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>

using namespace MapViewTestSupport;

void SavedPlaceSelectionTest::ordersEmbeddedAndStandaloneSelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapLocation location;
    location.beginSimulation();
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                          {QStringLiteral("location"), QVariant::fromValue(&location)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QQmlComponent observerComponent(&engine);
    observerComponent.setData(R"(
        import QtQuick
        QtObject {
            property var panel
            property var location
            property var window
            property var events: []
            function record(name) {
                events = events.concat([name + ":" + window.pageStack.layers.depth])
            }
            property Connections panelEvents: Connections {
                target: panel
                function onLocationChanged() { record("panel") }
                function onPlaceAddressChanged() { if (panel.placeAddress) record("address") }
            }
            property Connections locationEvents: Connections {
                target: location
                function onFollowingChanged() { if (!location.following) record("map") }
            }
        }
    )", QUrl());
    std::unique_ptr<QObject> observer(observerComponent.create());
    QVERIFY2(observer, qPrintable(observerComponent.errorString()));
    QVERIFY(observer->setProperty("window", QVariant::fromValue(window)));
    QVERIFY(observer->setProperty("panel", QVariant::fromValue(panel)));
    QVERIFY(observer->setProperty("location", QVariant::fromValue(&location)));
    const auto select = [&](QObject *page, const QPointF &point, const QString &address) {
        return QMetaObject::invokeMethod(page, "placeChosen", Q_ARG(QPointF, point),
                                         Q_ARG(QString, QStringLiteral("Favorite")),
                                         Q_ARG(QString, QStringLiteral("Group")), Q_ARG(QString, address));
    };

    // With no profiles, selected-tab state must survive closing and reopening.
    QVERIFY(QMetaObject::invokeMethod(window, "openMyPlaces", Q_ARG(QVariant, QVariant(1))));
    QTRY_VERIFY(layersReady(window));
    auto *embedded = sceneItem(window->contentItem(), QStringLiteral("myPlacesPage"));
    QVERIFY(embedded);
    QCOMPARE(window->property("myPlacesTab").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(embedded, "closeRequested"));
    QVERIFY(QMetaObject::invokeMethod(window, "openMyPlaces", Q_ARG(QVariant, window->property("myPlacesTab"))));
    QTRY_VERIFY(layersReady(window));
    embedded = sceneItem(window->contentItem(), QStringLiteral("myPlacesPage"));
    QVERIFY(embedded);
    QCOMPARE(embedded->property("selectedTab").toInt(), 1);
    location.recenter();
    QVERIFY(location.following());
    QVERIFY(select(embedded, QPointF(24.1, 56.9), QStringLiteral("Embedded address")));
    QCOMPARE(observer->property("events").toStringList(),
             (QStringList{QStringLiteral("map:1"), QStringLiteral("panel:1"), QStringLiteral("address:1")}));

    QVERIFY(observer->setProperty("events", QVariantList{}));
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(layersReady(window));
    auto *standalone = sceneItem(window->contentItem(), QStringLiteral("favoritesPage"));
    QVERIFY(standalone);
    location.recenter();
    QVERIFY(location.following());
    QVERIFY(select(standalone, QPointF(24.2, 57.0), QStringLiteral("Standalone address")));
    QCOMPARE(observer->property("events").toStringList(),
             (QStringList{QStringLiteral("panel:1"), QStringLiteral("address:1"), QStringLiteral("map:1")}));
}

void SavedPlaceSelectionTest::tapsBackAfterScrollingFavoriteNameOffscreen()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 520},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("addFavoriteDialog"));
    QVERIFY(dialog && dialog->property("compactLayout").toBool());
    QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "showFor", Q_ARG(QPointF, QPointF(7.42, 43.74)),
                                               Q_ARG(QString, QString()), Q_ARG(QString, QString()),
                                               Q_ARG(QString, QString())));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteName"));
    auto *description = sceneItem(window->contentItem(), QStringLiteral("favoriteDescription"));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("addFavoriteScroll"));
    auto *back = sceneItem(window->contentItem(), QStringLiteral("backFromFavorite"));
    auto *confirmation = dialog->findChild<QObject *>(QStringLiteral("favoriteExitConfirmation"));
    QVERIFY(name && description && scroll && back && confirmation);
    QVERIFY(description->setProperty("text", QStringLiteral("Riverside")));
    QTRY_VERIFY(name->hasActiveFocus());
    auto *view = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(view);
    QVERIFY(view->setProperty("contentY", 8));
    QVERIFY(name->hasActiveFocus());

    auto *touch = QTest::createTouchDevice();
    const auto start = view->mapToScene(QPointF(view->width() * 0.75, view->height() - 40)).toPoint();
    const auto end = view->mapToScene(QPointF(view->width() * 0.75, 40)).toPoint();
    auto swipe = QTest::touchEvent(window, touch, false);
    swipe.press(0, start, window).commit();
    for (int step = 1; step <= 6; ++step) {
        QTest::qWait(20);
        swipe.move(0, start + (end - start) * step / 6, window).commit();
    }
    swipe.release(0, end, window).commit();
    QTRY_VERIFY(view->property("atYEnd").toBool() && !view->property("moving").toBool());
    QVERIFY(name->mapToItem(scroll, QPointF(0, name->height())).y() <= 0);
    QVERIFY(!name->hasActiveFocus());
    QVERIFY(!confirmation->property("visible").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, back));
    QTRY_VERIFY(confirmation->property("opened").toBool());
    QCOMPARE(description->property("text").toString(), QStringLiteral("Riverside"));
    QCOMPARE(favorites.rowCount(), 0);
}

static void checkSavedPlaceActions(QQuickWindow *window)
{
    for (const auto &[name, label] : {
             std::pair{QStringLiteral("myPlacesAction"), QStringLiteral("My Places")},
             std::pair{QStringLiteral("favoritesAction"), QStringLiteral("Favorites")},
             std::pair{QStringLiteral("tracksAction"), QStringLiteral("Tracks")}}) {
        auto *action = window->findChild<QObject *>(name);
        QVERIFY(action);
        QCOMPARE(action->property("text").toString(), label);
        QVERIFY(action->property("enabled").toBool());
        QVERIFY(action->property("visible").toBool());
    }
}

namespace {
struct FavoriteRouteActions
{
    QQuickWindow *window;
    QPointingDevice *touch;

    void openMenu() const
    {
        auto *action = window->findChild<QObject *>(QStringLiteral("myPlacesAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
        QVERIFY(sceneItem(window->contentItem(), QStringLiteral("myPlacesPage")));
        auto *button = sceneItem(window->contentItem(), QStringLiteral("favoriteRouteActions"));
        QVERIFY(button && button->isVisible());
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        auto *menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
    }

    void choose(const char *name) const
    {
        auto *menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
        QVERIFY(menu);
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *item = sceneItem(content, QString::fromLatin1(name));
        QVERIFY(item && item->isVisible() && item->window());
        auto *menuWindow = item->window();
        const auto position = sceneCenter(item);
        QTest::touchEvent(menuWindow, touch).press(0, position, menuWindow);
        QTest::touchEvent(menuWindow, touch).release(0, position, menuWindow);
        QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("myPlacesPage")));
    }
};
}

void MapViewTest::closesFavoriteRoutesOnScroll()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    for (int i = 0; i < 26; ++i)
        QVERIFY(favorites.add(QStringLiteral("Sample %1").arg(i, 2, 10, QLatin1Char('0')),
                              QString(), {i * .001, i * .001}));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const FavoriteRouteActions actions{window, touch};
    actions.openMenu();
    if (QTest::currentTestFailed()) return;
    auto *menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    auto *list = sceneItem(window->contentItem(), QStringLiteral("favoriteList"));
    QVERIFY(menu && list);
    const auto original = menu->property("location").toPointF();
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    auto *button = sceneItem(window->contentItem(), QStringLiteral("favoriteRouteActions"));
    QVERIFY(button && CheckedTouch::tapControl(window, touch, button));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    auto *startAction = sceneItem(content, QStringLiteral("favoriteRouteStart"));
    QVERIFY(startAction);
    const QPoint stalePosition = sceneCenter(startAction);
    const auto y = list->property("contentY").toReal();
    const QPoint start = list->mapToScene(QPointF(list->width() * .5, list->height() * .8)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 12; ++step) {
        QTest::touchEvent(window, touch).move(0, start - QPoint(0, step * 12), window);
        QTest::qWait(15);
    }
    QTest::touchEvent(window, touch).release(0, start - QPoint(0, 144), window);
    QTRY_VERIFY(list->property("contentY").toReal() != y);
    QTRY_VERIFY(!menu->property("opened").toBool());
    auto *planner = window->findChild<MapView *>()->routePlanner();
    const auto previousState = planner->state();
    QTest::touchEvent(window, touch).press(0, stalePosition, window);
    QTest::touchEvent(window, touch).release(0, stalePosition, window);
    QCOMPARE(planner->state(), previousState);
    QCOMPARE(favorites.rowCount(), 26);
    auto *page = sceneItem(window->contentItem(), QStringLiteral("myPlacesPage"));
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("myPlacesPage")));
    actions.openMenu();
    if (QTest::currentTestFailed()) return;
    menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    list = sceneItem(window->contentItem(), QStringLiteral("favoriteList"));
    QVERIFY(menu && list);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    list->setProperty("contentY", y);
    QTRY_VERIFY(qAbs(list->property("contentY").toReal() - y) < 1);
    button = sceneItem(window->contentItem(), QStringLiteral("favoriteRouteActions"));
    QVERIFY(button && CheckedTouch::tapControl(window, touch, button));
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(menu->property("location").toPointF(), original);
    actions.choose("favoriteRouteStart");
    if (QTest::currentTestFailed()) return;
    planner->choosePoint({24.17, 56.93});
    QCOMPARE(planner->routeStart(), QGeoCoordinate(original.y(), original.x()));
}

void MapViewTest::routesEmbeddedFavoriteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const QPointF favorite(24.159, 56.926);
    QVERIFY(favorites.add(QStringLiteral("Favorite"), QString(), favorite));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    checkSavedPlaceActions(window);
    if (QTest::currentTestFailed())
        return;
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    auto *touch = QTest::createTouchDevice();
    const FavoriteRouteActions actions{window, touch};
    actions.openMenu();
    if (QTest::currentTestFailed())
        return;
    auto *menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    QVERIFY(menu);
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    auto *stop = sceneItem(content, QStringLiteral("favoriteRouteIntermediate"));
    QVERIFY(stop && !stop->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("myPlacesPage")));
    QVERIFY(CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), QStringLiteral("favoriteRouteActions"))));
    QTRY_VERIFY(menu->property("opened").toBool());
    actions.choose("favoriteRouteStart");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->state(), RoutePlanner::PickDestination);
    planner->choosePoint({24.17, 56.93});
    QCOMPARE(planner->routeStart(), QGeoCoordinate(favorite.y(), favorite.x()));

    planner->clear();
    actions.openMenu();
    if (QTest::currentTestFailed())
        return;
    actions.choose("favoriteRouteDestination");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(favorite.y(), favorite.x()));

    planner->clear();
    planner->beginTo({24.17, 56.93}, {});
    planner->choosePoint({24.15, 56.92});
    QTRY_VERIFY(planner->state() == RoutePlanner::Ready || planner->state() == RoutePlanner::Failed);
    actions.openMenu();
    if (QTest::currentTestFailed())
        return;
    menu = window->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    content = menu->property("contentItem").value<QQuickItem *>();
    stop = sceneItem(content, QStringLiteral("favoriteRouteIntermediate"));
    QVERIFY(stop && stop->isVisible());
    actions.choose("favoriteRouteIntermediate");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->stops(), QList<QPointF>{favorite});
}

namespace {
template<typename Tap>
void enterFavoriteAppearance(QQuickWindow *window, const Tap &tap)
{
    auto *descriptionCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteDescription"));
    auto *addressCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteAddress"));
    auto *colorCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteColor"));
    auto *iconCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteIcon"));
    auto *shapeCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteShape"));
    auto *createScroll = sceneItem(window->contentItem(), QStringLiteral("addFavoriteScroll"));
    QVERIFY(descriptionCreate && addressCreate && colorCreate && iconCreate && shapeCreate && createScroll);
    auto *preview = sceneItem(window->contentItem(), QStringLiteral("addFavoritePreview"));
    QVERIFY(preview);
    for (const auto &value : {QStringLiteral("red"), QStringLiteral("#f00")}) {
        QVERIFY(colorCreate->setProperty("text", value));
        QTRY_COMPARE(preview->property("markerColor").value<QColor>(), QColor::fromString(value));
    }
    QVERIFY(colorCreate->setProperty("text", QStringLiteral("not-a-color")));
    QCOMPARE(preview->property("markerColor").value<QColor>(), preview->property("fallbackColor").value<QColor>());
    QVERIFY(colorCreate->setProperty("text", QString()));
    QCOMPARE(preview->property("markerColor").value<QColor>(), preview->property("fallbackColor").value<QColor>());
    QVERIFY(descriptionCreate->setProperty("text", QStringLiteral("Riverside")));
    tap(QStringLiteral("favoriteAddress"));
    QTRY_VERIFY(addressCreate->hasActiveFocus());
    for (const char key : QByteArray("River Road"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(addressCreate->property("text").toString(), QStringLiteral("River Road"));
    QVERIFY(colorCreate->setProperty("text", QStringLiteral("#445566")));
    QVERIFY(iconCreate->setProperty("text", QStringLiteral("special_walking")));
    auto *createFlickable = createScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(createFlickable);
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveFavorite"));
    QVERIFY(save);
    window->setHeight(520);
    QTRY_VERIFY(createFlickable->property("contentHeight").toDouble() > createFlickable->height());
    waitForLayers(window);
    const auto fixedSavePosition = sceneCenter(save);
    QVERIFY(fixedSavePosition.y() > sceneCenter(createFlickable).y());
    QVERIFY(window->geometry().translated(-window->position()).contains(fixedSavePosition));
    QVERIFY(createFlickable->setProperty("contentY", createFlickable->property("contentHeight").toDouble()
                                                    - createFlickable->height()));
    waitForLayers(window);
    QCOMPARE(sceneCenter(save), fixedSavePosition);
    auto *addSwatch = sceneItem(window->contentItem(), QStringLiteral("addFavoriteColorChoice-0"));
    auto *addHeart = sceneItem(window->contentItem(), QStringLiteral("addFavoriteIconChoice-special_heart"));
    QVERIFY(addSwatch && addHeart);
    tap(QStringLiteral("addFavoriteColorChoice-0"));
    QVERIFY(addSwatch->property("checked").toBool());
    tap(QStringLiteral("addFavoriteColorChoice-0"));
    QVERIFY(addSwatch->property("checked").toBool());
    tap(QStringLiteral("addFavoriteIconChoice-special_heart"));
    QVERIFY(addHeart->property("checked").toBool());
    tap(QStringLiteral("addFavoriteIconChoice-special_heart"));
    QVERIFY(addHeart->property("checked").toBool());
    QVERIFY(colorCreate->setProperty("text", QStringLiteral("#445566")));
    QVERIFY(iconCreate->setProperty("text", QStringLiteral("special_walking")));
    tap(QStringLiteral("favoriteShape"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteCreateShape-2")));
    waitForLayers(window);
    tap(QStringLiteral("favoriteCreateShape-2"));
    QTRY_COMPARE(shapeCreate->property("currentIndex").toInt(), 2);
}

template<typename Tap>
void dismissUnchangedFavorite(QQuickWindow *window, QObject *dialog, Favorites &favorites, const Tap &tap)
{
    auto *confirmation = dialog->findChild<QObject *>(QStringLiteral("favoriteExitConfirmation"));
    QVERIFY(confirmation);
    QSignalSpy prompts(confirmation, SIGNAL(aboutToShow()));
    QVERIFY(prompts.isValid());
    for (const auto *button : {"cancelFavorite", "backFromFavorite"}) {
        tap(QStringLiteral("favoritePlace"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteName"));
        auto *save = sceneItem(window->contentItem(), QStringLiteral("saveFavorite"));
        QVERIFY(name && save);
        QCOMPARE(name->property("text").toString(), QString());
        QVERIFY(!save->isEnabled());
        tap(QString::fromLatin1(button));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(prompts.size(), 0);
        QCOMPARE(favorites.rowCount(), 0);
    }

    QVERIFY(QMetaObject::invokeMethod(dialog, "showFor", Q_ARG(QPointF, QPointF(24, 57)),
                                      Q_ARG(QString, QStringLiteral("Camp")), Q_ARG(QString, QStringLiteral("Trips")),
                                      Q_ARG(QString, QStringLiteral("#445566"))));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteName"));
    QVERIFY(name);
    QTRY_VERIFY(name->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_2);
    QCOMPARE(name->property("text").toString(), QStringLiteral("Camp2"));
    QTest::keyClick(window, Qt::Key_Backspace);
    QCOMPARE(name->property("text").toString(), QStringLiteral("Camp"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(prompts.size(), 0);
    QCOMPARE(favorites.rowCount(), 0);
}

template<typename Tap>
void createFavoriteFromExit(QQuickWindow *window, QObject *dialog, Favorites &favorites, const Tap &tap)
{
    tap(QStringLiteral("favoritePlace"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *field = sceneItem(window->contentItem(), QStringLiteral("favoriteName"));
    QVERIFY(field);
    QTRY_VERIFY(field->hasActiveFocus());
    auto *exitConfirmation = dialog->findChild<QObject *>(QStringLiteral("favoriteExitConfirmation"));
    QVERIFY(exitConfirmation);
    auto *missingName = sceneItem(window->contentItem(), QStringLiteral("favoriteMissingName"));
    QVERIFY(missingName);
    QCOMPARE(field->property("text").toString(), QString());
    auto *address = sceneItem(window->contentItem(), QStringLiteral("favoriteAddress"));
    QVERIFY(address);
    tap(QStringLiteral("favoriteAddress"));
    QTRY_VERIFY(address->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_5);
    QCOMPARE(address->property("text").toString(), QStringLiteral("5"));

    tap(QStringLiteral("backFromFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    FavoriteAccessibility::checkExitConfirmation(window->contentItem());
    QVERIFY(!QTest::currentTestFailed());
    tap(QStringLiteral("saveFavoriteFromExit"));
    QTRY_VERIFY(!exitConfirmation->property("visible").toBool());
    QTRY_VERIFY(missingName->isVisible());
    QCOMPARE(address->property("text").toString(), QStringLiteral("5"));
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(dialog->property("visible").toBool());

    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    tap(QStringLiteral("discardFavorite"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(favorites.rowCount(), 0);

    tap(QStringLiteral("favoritePlace"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(field->hasActiveFocus());
    QVERIFY(!missingName->isVisible());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("River walk"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(field->property("text").toString(), QStringLiteral("River walk"));
    enterFavoriteAppearance(window, tap);
    if (QTest::currentTestFailed())
        return;
    tap(QStringLiteral("cancelFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-favorite-exit-confirmation.png"));
    tap(QStringLiteral("keepEditingFavorite"));
    QTRY_VERIFY(!exitConfirmation->property("visible").toBool());
    QVERIFY(dialog->property("visible").toBool());
    QCOMPARE(field->property("text").toString(), QStringLiteral("River walk"));
    QCOMPARE(favorites.rowCount(), 0);
    tap(QStringLiteral("cancelFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    tap(QStringLiteral("saveFavoriteFromExit"));
    QTRY_COMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("address")).toString(), QStringLiteral("River Road"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    window->setHeight(720);
}

template<typename Tap>
void editFavoriteDetails(QQuickWindow *window, Favorites &favorites, const Tap &tap)
{
    const auto seed = favorites.favoriteDetails(0);
    QVERIFY(favorites.editFavoriteAppearance(0, seed, seed.value(QStringLiteral("name")).toString(),
        seed.value(QStringLiteral("group")).toString(), seed.value(QStringLiteral("description")).toString(),
        seed.value(QStringLiteral("address")).toString(),
        {{QStringLiteral("color"), QStringLiteral("#80445566")},
         {QStringLiteral("icon"), QStringLiteral("custom_unknown_icon")}}));
    tap(QStringLiteral("editFavorite"));
    auto *editPoint = window->findChild<QObject *>(QStringLiteral("editFavoriteDialog"));
    QVERIFY(editPoint);
    QTRY_VERIFY(editPoint->property("visible").toBool());
    auto *title = sceneItem(window->contentItem(), QStringLiteral("editFavoriteName"));
    QVERIFY(title);
    QCOMPARE(title->property("text").toString(), QStringLiteral("River walk"));
    const auto original = favorites.favoriteDetails(0);
    auto *editScroll = sceneItem(window->contentItem(), QStringLiteral("editFavoriteScroll"));
    QVERIFY(editScroll);
    auto *editView = editScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(editView);
    auto *editPreview = sceneItem(window->contentItem(), QStringLiteral("editFavoritePreview"));
    auto *editColor = sceneItem(window->contentItem(), QStringLiteral("editFavoriteColor"));
    QVERIFY(editPreview && editColor);
    for (const auto &value : {QStringLiteral("red"), QStringLiteral("#f00")}) {
        QVERIFY(editColor->setProperty("text", value));
        QTRY_COMPARE(editPreview->property("markerColor").value<QColor>(), QColor::fromString(value));
    }
    for (const auto &value : {QString(), QStringLiteral("not-a-color")}) {
        QVERIFY(editColor->setProperty("text", value));
        QCOMPARE(editPreview->property("markerColor").value<QColor>(),
                 editPreview->property("fallbackColor").value<QColor>());
    }
    QVERIFY(editView->setProperty("contentY", editView->property("contentHeight").toReal() - editView->height()));
    waitForLayers(window);
    tap(QStringLiteral("editFavoriteColorChoice-0"));
    auto *selectedSwatch = sceneItem(window->contentItem(), QStringLiteral("editFavoriteColorChoice-0"));
    QVERIFY(selectedSwatch && selectedSwatch->property("checked").toBool());
    tap(QStringLiteral("editFavoriteColorChoice-0"));
    QVERIFY(selectedSwatch->property("checked").toBool());
    tap(QStringLiteral("editFavoriteIconChoice-special_heart"));
    auto *selectedHeart = sceneItem(window->contentItem(), QStringLiteral("editFavoriteIconChoice-special_heart"));
    QVERIFY(selectedHeart && selectedHeart->property("checked").toBool());
    tap(QStringLiteral("editFavoriteIconChoice-special_heart"));
    QVERIFY(selectedHeart->property("checked").toBool());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("editFavoriteIcon"))->property("text").toString(),
             QStringLiteral("special_heart"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!editPoint->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0), original);
    tap(QStringLiteral("editFavorite"));
    QTRY_VERIFY(editPoint->property("visible").toBool());
    QTRY_COMPARE(editView->property("contentY").toDouble(), 0.0);
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("editFavoriteColor"))->property("text").toString(),
             original.value(QStringLiteral("color")).toString());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("editFavoriteIcon"))->property("text").toString(),
             original.value(QStringLiteral("icon")).toString());
    QVERIFY(title->setProperty("text", QStringLiteral("River walk preserved")));
    tap(QStringLiteral("saveEditedFavorite"));
    QTRY_VERIFY(!editPoint->property("visible").toBool());
    const auto preserved = favorites.favoriteDetails(0);
    QCOMPARE(preserved.value(QStringLiteral("color")).toString(), QStringLiteral("#80445566"));
    QCOMPARE(preserved.value(QStringLiteral("icon")).toString(), QStringLiteral("custom_unknown_icon"));
    QCOMPARE(preserved.value(QStringLiteral("background")), original.value(QStringLiteral("background")));
    tap(QStringLiteral("editFavorite"));
    QTRY_VERIFY(editPoint->property("visible").toBool());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("editFavoriteColor"))->property("text").toString(),
             QStringLiteral("#80445566"));
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("editFavoriteIcon"))->property("text").toString(),
             QStringLiteral("custom_unknown_icon"));
    QVERIFY(title->setProperty("text", QStringLiteral("Riverside walk")));
    auto *description = sceneItem(window->contentItem(), QStringLiteral("editFavoriteDescription"));
    QVERIFY(description);
    QVERIFY(description->setProperty("text", QStringLiteral("Path along the river")));
    auto *pointColor = sceneItem(window->contentItem(), QStringLiteral("editFavoriteColor"));
    auto *pointIcon = sceneItem(window->contentItem(), QStringLiteral("editFavoriteIcon"));
    QVERIFY(pointColor && pointIcon);
    auto *swatch = sceneItem(window->contentItem(), QStringLiteral("editFavoriteColorChoice-0"));
    auto *heart = sceneItem(window->contentItem(), QStringLiteral("editFavoriteIconChoice-special_heart"));
    QVERIFY(swatch && heart);
    auto *accessibleSwatch = QAccessible::queryAccessibleInterface(swatch);
    auto *accessibleHeart = QAccessible::queryAccessibleInterface(heart);
    QVERIFY(accessibleSwatch && accessibleHeart);
    QCOMPARE(accessibleSwatch->text(QAccessible::Name), QStringLiteral("Set favorite color to #d00d0d"));
    QCOMPARE(accessibleHeart->text(QAccessible::Name), QStringLiteral("Heart"));
    {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral("osmlin_fr"), QCoreApplication::applicationDirPath()));
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto cleanup = qScopeGuard([&] {
            QCoreApplication::removeTranslator(&translator);
            qmlEngine(window)->retranslate();
        });
        qmlEngine(window)->retranslate();
        QCOMPARE(accessibleSwatch->text(QAccessible::Name),
                 QString::fromUtf8("Définir la couleur du favori sur #d00d0d"));
        QCOMPARE(accessibleHeart->text(QAccessible::Name), QString::fromUtf8("Cœur"));
    }
    QVERIFY(pointColor->setProperty("text", QStringLiteral("#445566")));
    QVERIFY(pointIcon->setProperty("text", QStringLiteral("special_walking")));
    auto *shape = sceneItem(window->contentItem(), QStringLiteral("editFavoriteShape"));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("editFavoriteScroll"));
    QVERIFY(shape && scroll);
    auto *flickable = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flickable);
    QVERIFY(flickable->setProperty("contentY", qMax(0.0, flickable->property("contentHeight").toDouble()
                                                       - flickable->height())));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(shape))));
    waitForLayers(window);
    tap(QStringLiteral("editFavoriteShape"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("editFavoriteShape-octagon")));
    waitForLayers(window);
    tap(QStringLiteral("editFavoriteShape-octagon"));
    QTRY_COMPARE(shape->property("currentValue").toString(), QStringLiteral("octagon"));
    saveScreenshot(window, QStringLiteral("phone-edit-favorite.png"));
    tap(QStringLiteral("saveEditedFavorite"));
    QTRY_VERIFY(!editPoint->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("description")).toString(),
             QStringLiteral("Path along the river"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("background")).toString(),
             QStringLiteral("octagon"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("color")).toString(),
             QStringLiteral("#ff445566"));
    saveScreenshot(window, QStringLiteral("phone-favorites.png"));
}
}

void MapViewTest::addsFavoriteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    int lookupRequests = 0;
    NavigationHistoryRecorder recorder(map->routePlanner(), &navigation,
        [&lookupRequests](const QPointF &, NavigationHistoryRecorder::Completion) { ++lookupRequests; });
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF location(24.159547, 56.92607);
    map->restoreMaps({fixture}, location, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const QPoint position = sceneCenter(map) + QPoint(40, 35);
    auto *touch = QTest::createTouchDevice();
    auto *dialog = window->findChild<QObject *>(QStringLiteral("addFavoriteDialog"));
    QVERIFY(dialog);
    QTest::touchEvent(window, touch).press(0, position, window);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *primaryActions = sceneItem(panel, QStringLiteral("placePrimaryActions"));
    QVERIFY(primaryActions && primaryActions->isVisible());
    for (const auto *name : {"favoritePlace", "markPlace", "sharePlace", "openPlaceActions"}) {
        auto *action = sceneItem(primaryActions, QString::fromLatin1(name));
        QVERIFY2(action && action->isVisible(), name);
    }
    FavoriteAccessibility::checkPlaceActions(primaryActions);
    QVERIFY(!QTest::currentTestFailed());
    const auto selected = panel->property("location").toPointF();
    const auto tap = [&](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto center = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    openPlaceActions(window, touch);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet && actionsSheet->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QVERIFY(panel->isVisible());
    QVERIFY(panel->setProperty("markersAvailable", false));
    auto *marker = sceneItem(primaryActions, QStringLiteral("markPlace"));
    QVERIFY(marker && marker->isVisible());
    QTRY_VERIFY(!marker->isEnabled());
    QSignalSpy markerRequested(panel, SIGNAL(markerRequested()));
    QVERIFY(markerRequested.isValid());
    tap(QStringLiteral("markPlace"));
    QCOMPARE(markerRequested.size(), 0);
    QVERIFY(panel->setProperty("markersAvailable", true));
    tap(QStringLiteral("togglePlaceDetails"));
    QTRY_VERIFY(panel->property("detailsExpanded").toBool());
    QTRY_COMPARE(panel->height(), qRound(panel->parentItem()->height() * 0.75));
    tap(QStringLiteral("placeSheetHeight"));
    QTRY_COMPARE(panel->height(), panel->parentItem()->height());
    auto *compass = sceneItem(window->contentItem(), QStringLiteral("mapCompass"));
    QVERIFY(compass);
    QTRY_VERIFY(!compass->isVisible());
    tap(QStringLiteral("closePlace"));
    QTRY_VERIFY(!panel->property("detailsExpanded").toBool());
    QTRY_VERIFY(panel->height() < panel->parentItem()->height());
    QVERIFY(panel->isVisible());
    QCOMPARE(panel->property("location").toPointF(), selected);
    QTRY_VERIFY(compass->isVisible());
    auto *coordinateHeader = sceneItem(panel, QStringLiteral("togglePlaceCoordinates"));
    QVERIFY(coordinateHeader && coordinateHeader->isVisible());
    auto *mapPage = window->findChild<QObject *>(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    QSignalSpy notifications(mapPage, SIGNAL(notificationRequested(QString)));
    QVERIFY(notifications.isValid());
    const auto coordinateCenter = sceneCenter(coordinateHeader);
    QTest::touchEvent(window, touch).press(0, coordinateCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("%1, %2")
        .arg(selected.y(), 0, 'f', 6).arg(selected.x(), 0, 'f', 6));
    QTest::touchEvent(window, touch).release(0, coordinateCenter, window);
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.takeFirst().at(0).toString(), QStringLiteral("Copied to clipboard"));
    saveScreenshot(window, QStringLiteral("phone-selected-place.png"));
    dismissUnchangedFavorite(window, dialog, favorites, tap);
    if (QTest::currentTestFailed())
        return;
    createFavoriteFromExit(window, dialog, favorites, tap);
    if (QTest::currentTestFailed())
        return;

    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry")));
    waitForLayers(window);
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading"));
    QVERIFY(heading && heading->isVisible() && heading->isEnabled());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Button);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("Favorites"));
    QCOMPARE(accessibleHeading->text(QAccessible::Description), QStringLiteral("Favorites group actions"));
    QVERIFY(QTest::qWaitForWindowActive(window));
    for (int presses = 0; presses < 80 && !heading->hasActiveFocus(); ++presses)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(heading->hasActiveFocus(), "Favorite group heading is not reachable with Tab");
    QTest::keyClick(window, Qt::Key_Space);
    auto *groupActions = window->findChild<QObject *>(QStringLiteral("favoriteGroupActions"));
    QVERIFY(groupActions);
    QTRY_VERIFY(groupActions->property("opened").toBool());
    tap(QStringLiteral("favoriteGroupShowOnMap"));
    QTRY_VERIFY(!favorites.groupVisible(favorites.groups().constFirst()));
    tap(QStringLiteral("favoriteGroupShowOnMap"));
    QTRY_VERIFY(favorites.groupVisible(favorites.groups().constFirst()));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!groupActions->property("visible").toBool());
    QTRY_VERIFY(heading->hasActiveFocus());
    tap(QStringLiteral("favoriteGroupHeading"));
    QTRY_VERIFY(groupActions->property("opened").toBool());
    tap(QStringLiteral("editFavoriteGroupAppearanceAction"));
    auto *edit = window->findChild<QObject *>(QStringLiteral("editFavoriteGroupDialog"));
    QVERIFY(edit);
    QTRY_VERIFY(edit->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupName"));
    QVERIFY(name);
    QVERIFY(name->setProperty("text", QStringLiteral("Walks")));
    auto *icon = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupIcon"));
    QVERIFY(icon);
    QVERIFY(icon->setProperty("text", QStringLiteral("special_walking")));
    saveScreenshot(window, QStringLiteral("phone-favorite-group-appearance.png"));
    tap(QStringLiteral("favoriteGroupVisible"));
    tap(QStringLiteral("saveFavoriteGroup"));
    QTRY_VERIFY(!edit->property("visible").toBool());
    QCOMPARE(favorites.groups(), QStringList{QStringLiteral("Walks")});
    QCOMPARE(favorites.groupIcon(QStringLiteral("Walks")), QStringLiteral("special_walking"));
    QVERIFY(!favorites.groupVisible(QStringLiteral("Walks")));
    waitForLayers(window);
    editFavoriteDetails(window, favorites, tap);
    if (QTest::currentTestFailed())
        return;
    auto *entry = sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"));
    QVERIFY(entry);
    const auto favorite = entry->property("location").toPointF();
    QVERIFY(QLineF(location, favorite).length() > 0.00001);
    auto *favoritesPage = window->findChild<QObject *>(QStringLiteral("favoritesPage"));
    QVERIFY(favoritesPage);
    auto *planner = map->routePlanner();
    planner->beginTo(location, {});
    planner->choosePoint(location + QPointF(0.001, 0.001));
    QTRY_VERIFY(planner->state() == RoutePlanner::Ready || planner->state() == RoutePlanner::Failed);
    auto *menu = favoritesPage->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    QVERIFY(menu);
    tap(QStringLiteral("favoriteRouteActions"));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *intermediate = sceneItem(content, QStringLiteral("favoriteRouteIntermediate"));
    QVERIFY(intermediate && intermediate->isVisible() && intermediate->window());
    const auto stop = sceneCenter(intermediate);
    auto *menuWindow = intermediate->window();
    QTest::touchEvent(menuWindow, touch).press(0, stop, menuWindow);
    QTest::touchEvent(menuWindow, touch).release(0, stop, menuWindow);
    QTRY_COMPARE(planner->stops(), QList<QPointF>{favorite});
    planner->clear();
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    entry = sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"));
    QVERIFY(entry);
    QTest::touchEvent(window, touch).press(0, sceneCenter(entry), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(entry), window);
    QTRY_VERIFY(QLineF(map->center(), favorite).length() < 0.00001);
    waitForLayers(window);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("Riverside walk"));
    auto *share = sceneItem(window->contentItem(), QStringLiteral("sharePlace"));
    QVERIFY(share);
    revealControl(share);
    tap(QStringLiteral("sharePlace"));
    auto *shareDialog = panel->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QVERIFY(shareDialog);
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QTRY_VERIFY(!window->grabWindow().isNull());
    tap(QStringLiteral("copyPlaceName"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Riverside walk"));
    tap(QStringLiteral("sharePlace"));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QTRY_VERIFY(!window->grabWindow().isNull());
    tap(QStringLiteral("copyPlaceAddress"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("River Road"));
    auto *routeTo = sceneItem(window->contentItem(), QStringLiteral("routeToPlace"));
    QVERIFY(routeTo);
    QVERIFY(navigation.clear());
    lookupRequests = 0;
    revealControl(routeTo);
    tap(QStringLiteral("routeToPlace"));
    QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::PickStart);
    QCOMPARE(lookupRequests, 0);
    QCOMPARE(navigation.count(), 1);
    SearchHistory reopenedNavigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    QCOMPARE(reopenedNavigation.count(), 1);
    QCOMPARE(reopenedNavigation.data(reopenedNavigation.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("Riverside walk"));
    QTRY_VERIFY(!panel->isVisible());
    const auto start = sceneCenter(map) - QPoint(75, 65);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).release(0, start, window);
    QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::Ready);
    QVERIFY(QLineF(map->routePlanner()->points().constLast(), favorite).length() < 0.005);
}
