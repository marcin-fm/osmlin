#include <OsmAndCore/QtExtensions.h>

#include "SearchHeaderTest.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "search/MapSearch.h"
#include "mapview/FramePresentation.h"
#include "mapview/TestSupport.h"
#include "mapview/search/ClearActionGeometry.h"
#include "mapview/search/SearchTestSupport.h"
#include "mapview/search/SearchMapWindow.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QPointingDevice>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <functional>

using namespace MapViewTestSupport;

namespace {

class SearchHeaderWindow
{
public:
    SearchHeaderWindow(const QTemporaryDir &directory, int width, int height,
                       ApplicationProfiles *profiles = nullptr, MapDownloads *downloads = nullptr)
        : history(directory.filePath(QStringLiteral("history.json"))),
          width(width)
    {
        QVariantMap properties{
            {QStringLiteral("width"), width},
            {QStringLiteral("height"), height},
            {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}
        };
        if (profiles)
            properties.insert(QStringLiteral("profiles"), QVariant::fromValue(profiles));
        if (downloads)
            properties.insert(QStringLiteral("downloads"), QVariant::fromValue(downloads));
        engine.setInitialProperties(properties);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    }

    void show()
    {
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        window->showNormal();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QCOMPARE(window->width(), width);
    }

    bool tap(QQuickItem *target)
    {
        if (!target || !target->isVisible())
            return false;
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    }

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    QQuickItem *actionButton(QObject *action) const
    {
        return findAction(window->contentItem(), action);
    }

    static QQuickItem *findAction(QQuickItem *parent, QObject *action)
    {
        if (parent->isVisible() && parent->property("action").value<QObject *>() == action
            && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *match = findAction(child, action))
                return match;
        return nullptr;
    }

    void openSearch(QObject *searchAction, QObject *layers)
    {
        auto *button = item("compactAction-searchAction");
        if (!button || !button->isVisible())
            button = actionButton(searchAction);
        QVERIFY(tap(button));
        QTRY_COMPARE(layers->property("depth").toInt(), 2);
        QTRY_VERIFY(item("placeQuery") && item("placeQuery")->isVisible());
        waitForLayers(window);
    }

    SearchHistory history;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QPointingDevice *touch = QTest::createTouchDevice();
    const int width;
};

} // namespace

void SearchHeaderTest::showsMissingOfflineMapForCategories()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    SearchHeaderWindow fixture(directory, 360, 580, nullptr, &downloads);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(map && action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(fixture.item("searchCategories"));
    waitForLayers(window);
    QVERIFY(fixture.tap(fixture.item("searchCategories")));
    QTRY_COMPARE(fixture.item("searchTabs")->property("currentIndex").toInt(), 1);
    for (const auto &category : {QStringLiteral("emergency"), QStringLiteral("accomodation")}) {
        map->search()->selectCategory(category);
        QTRY_COMPARE(map->search()->category(), category);
        QTRY_VERIFY(!map->search()->busy());
        QTRY_VERIFY(fixture.item("searchPlaceholder") && fixture.item("searchPlaceholder")->isVisible());
        QTRY_COMPARE(fixture.item("searchPlaceholder")->property("text").toString(), QStringLiteral("No offline map open"));
        QTRY_VERIFY(fixture.item("searchOfflineMaps") && fixture.item("searchOfflineMaps")->isVisible());
    }
    QSignalSpy clicked(fixture.item("searchOfflineMaps"), SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QTest::qWait(500);
    QVERIFY(waitForFramePresentation(window, FrameRequest::RequestUpdate));
    QVERIFY(fixture.tap(fixture.item("searchOfflineMaps")));
    QTRY_COMPARE(clicked.size(), 1);
    QTRY_VERIFY(fixture.item("firstRunOfflineMapsPage") && fixture.item("firstRunOfflineMapsPage")->isVisible());
    auto *back = fixture.item("firstRunOfflineMapsPage")->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(fixture.item("searchOfflineMaps") && fixture.item("searchOfflineMaps")->isVisible());
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable() && map->search()->hasOfflineMap());
    map->search()->selectCategory(QStringLiteral("emergency"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_VERIFY(fixture.item("searchMoreEmptyMessage") && fixture.item("searchMoreEmptyMessage")->isVisible());
    QCOMPARE(fixture.item("searchMoreEmptyMessage")->property("text").toString(),
             QStringLiteral("No places found nearby. Search further or try a different name."));
    QVERIFY(!fixture.item("searchOfflineMaps")->isVisible());
}

void SearchHeaderTest::showsPopulatedOfflineCategory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    SearchTestSupport::SearchMapWindow fixture;
    fixture.open(poiMap, QPointF(13.73815, 51.04933));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    QTRY_VERIFY(map->mapAvailable() && map->search()->hasOfflineMap());
    QTRY_VERIFY(QLineF(map->center(), QPointF(13.73815, 51.04933)).length() < 0.00001);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    SearchTestSupport::tapSearchItem(window, touch, QStringLiteral("searchCategories"));
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchTabs"))->property("currentIndex").toInt(), 1);
    map->search()->selectCategory(QStringLiteral("sustenance"));
    QTRY_VERIFY(!map->search()->busy() && map->search()->rowCount() > 0);
    const auto titleRole = map->search()->roleNames().key("placeTitle");
    bool found = false;
    for (int row = 0; row < map->search()->rowCount(); ++row)
        found |= map->search()->data(map->search()->index(row), titleRole).toString().contains(QStringLiteral("Biergarten"));
    QVERIFY(found);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult"))
                && sceneItem(window->contentItem(), QStringLiteral("searchResult"))->isVisible());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchPlaceholder"))->isVisible());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchOfflineMaps"))->isVisible());
}

void SearchHeaderTest::opensCategorySuggestionFromHistory_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<bool>("touch");
    QTest::newRow("desktop-keyboard") << 1090 << false;
    QTest::newRow("phone-keyboard") << 360 << false;
    QTest::newRow("desktop-touch") << 1090 << true;
    QTest::newRow("phone-touch") << 360 << true;
}

void SearchHeaderTest::opensCategorySuggestionFromHistory()
{
    QFETCH(int, width);
    QFETCH(bool, touch);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHeaderWindow fixture(directory, width, 710);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("searchTabs"));
    waitForLayers(window);
    auto *query = fixture.item("placeQuery");
    auto *tabs = fixture.item("searchTabs");
    auto *page = fixture.item("searchPage");
    QVERIFY(query && tabs && page);
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(page->property("showingHistory").toBool());
    QTRY_VERIFY(query->hasActiveFocus());
    for (const auto key : {Qt::Key_C, Qt::Key_A, Qt::Key_F, Qt::Key_E})
        QTest::keyClick(window, key);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    auto *results = fixture.item("searchResults");
    QVERIFY(results);
    QTRY_VERIFY(results->property("count").toInt() >= 2);
    QQuickItem *row = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex",
        Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 1)) && row
        && row->property("placeTitle").toString() == QStringLiteral("Cafe"));
    if (touch) {
        QVERIFY(fixture.tap(row));
    } else {
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(row->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Return);
    }
    auto *search = page->property("search").value<QObject *>();
    QVERIFY(search);
    QTRY_VERIFY(!search->property("category").toString().isEmpty());
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 1);
    QVERIFY(!page->property("showingHistory").toBool());
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QVERIFY(fixture.item("clearPoiCategory")->isVisible());
    QVERIFY(!fixture.item("searchHistoryFilter") || !fixture.item("searchHistoryFilter")->isVisible());
    // At phone width the tab strip clips History; widen before tapping it.
    window->resize(1090, 710);
    QTRY_COMPARE(window->width(), 1090);
    waitForLayers(window);
    auto *historyTab = fixture.item("searchHistoryTab");
    QVERIFY(historyTab);
    historyTab->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(search->property("category").toString().isEmpty());
    QTRY_VERIFY(page->property("showingHistory").toBool());
    QTRY_VERIFY(fixture.item("searchHistoryFilter") && fixture.item("searchHistoryFilter")->isVisible());
}

void SearchHeaderTest::keepsSearchKeyboardFocusOnOpenAndResize()
{
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([&] { QGuiApplication::setLayoutDirection(originalDirection); });
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        SearchHeaderWindow fixture(directory, 1090, 710);
        fixture.show();
        if (QTest::currentTestFailed())
            return;
        auto *window = fixture.window;
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(fixture.item("placeQuery"));
        waitForLayers(window);
        auto *query = fixture.item("placeQuery");
        auto *tabs = fixture.item("searchTabs");
        auto *first = fixture.item("searchEverywhere");
        auto *clear = fixture.item("clearPlaceQuery");
        QVERIFY(query && tabs && first && clear);
        QTest::qWait(500);
        QTRY_VERIFY(query->hasActiveFocus());
        for (const auto key : {Qt::Key_C, Qt::Key_A, Qt::Key_F, Qt::Key_E})
            QTest::keyClick(window, key);
        QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(first->hasActiveFocus());
        window->resize(360, 620);
        QTRY_VERIFY(!tabs->isVisible());
        QTRY_VERIFY(clear->isVisible() && clear->hasActiveFocus());
        QVERIFY(clear->property("visualFocus").toBool());
        window->resize(640, 320);
        window->resize(360, 620);
        QTest::keyClick(window, direction == Qt::LeftToRight ? Qt::Key_Right : Qt::Key_Left);
        QVERIFY(!first->hasActiveFocus());
        QVERIFY(!fixture.item("searchAddress")->hasActiveFocus());
        QVERIFY(clear->hasActiveFocus());
        window->resize(1090, 710);
        QTRY_VERIFY(tabs->isVisible() && !clear->isVisible());
        auto *currentTab = tabs->property("currentItem").value<QQuickItem *>();
        QTRY_VERIFY(currentTab && currentTab->isVisible() && currentTab->hasActiveFocus());
    }
}

void SearchHeaderTest::preservesAddressQueryOnTouchReopen_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("compact") << 390;
    QTest::newRow("wide") << 1100;
}

void SearchHeaderTest::preservesAddressQueryOnTouchReopen()
{
    QFETCH(int, width);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHeaderWindow fixture(directory, width, 720);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;

    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    fixture.openSearch(searchAction, layers);
    if (QTest::currentTestFailed())
        return;
    auto *tabs = fixture.item("searchTabs");
    QVERIFY(tabs && tabs->isVisible());
    QVERIFY(fixture.tap(fixture.item("searchAddress")));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    auto *query = fixture.item("placeQuery");
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    for (const char key : QByteArray("cafe"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_COMPARE(tabs->isVisible(), width == 1100);
    auto *closeAction = window->findChild<QObject *>(QStringLiteral("closeSearchAction"));
    QVERIFY(closeAction);
    QQuickItem *closeButton = nullptr;
    QTRY_VERIFY((closeButton = fixture.actionButton(closeAction)));
    QVERIFY(fixture.tap(closeButton));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    fixture.openSearch(searchAction, layers);
    if (QTest::currentTestFailed())
        return;
    query = fixture.item("placeQuery");
    tabs = fixture.item("searchTabs");
    QVERIFY(query && tabs);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_COMPARE(tabs->isVisible(), width == 1100);
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
}

void SearchHeaderTest::clearsWideSearchHeaderAfterReopen()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    SearchHeaderWindow fixture(directory, 1100, 720, &profiles);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("placeQuery")->isVisible());
    QTRY_VERIFY(fixture.item("searchTabs") && fixture.item("searchTabs")->isVisible());
    waitForLayers(window);
    auto *query = fixture.item("placeQuery");
    auto *tabs = fixture.item("searchTabs");

    const auto type = [window](const QByteArray &text) {
        for (const char key : text)
            QTest::keyClick(window, key);
    };
    const auto clear = [window] {
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Backspace);
    };
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    type("Luxembourg");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("Luxembourg"));
    QVERIFY(tabs->isVisible());
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(fixture.item("searchHistoryTab") && fixture.item("searchHistoryTab")->isVisible());

    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("wide-search-before-categories.png"));
    QVERIFY(fixture.tap(fixture.item("searchCategories")));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 1);
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    type("cafe");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 1);
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 1);

    QVERIFY(fixture.tap(fixture.item("searchAddress")));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    type("cafe");
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *page = query->parentItem();
    while (page && page->metaObject()->indexOfSignal("closeRequested()") < 0)
        page = page->parentItem();
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("placeQuery")->isVisible());
    waitForLayers(window);
    query = fixture.item("placeQuery");
    tabs = fixture.item("searchTabs");
    QVERIFY(query && tabs);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    clear();
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
}

void SearchHeaderTest::opensWideSearchHeaderWithinWindow()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    SearchHeaderWindow fixture(directory, 1100, 720, &profiles);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("placeQuery")->isVisible());
    QTRY_VERIFY(fixture.item("searchTabs") && fixture.item("searchTabs")->isVisible());
    waitForLayers(window);
    auto *tabs = fixture.item("searchTabs");
    const auto bounds = [tabs] {
        return tabs->mapRectToScene(QRectF(0, 0, tabs->width(), tabs->height()));
    };
    QTRY_VERIFY(bounds().width() > 0 && bounds().height() > 0);
    QTRY_VERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds()));

    auto *query = fixture.item("placeQuery");
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(tabs->isVisible());
    auto *address = fixture.item("searchAddress");
    QVERIFY(address && address->isVisible());
    QVERIFY(fixture.tap(address));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 3);
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(fixture.item("searchByCity") && fixture.item("searchByCity")->isVisible());
    QVERIFY(fixture.item("searchByPostcode") && fixture.item("searchByPostcode")->isVisible());
    QVERIFY(fixture.item("addressCoordinateSearch") && !fixture.item("addressCoordinateSearch")->isVisible());
    const auto cityRect = [&fixture] {
        return fixture.item("searchByCity")->mapRectToScene(fixture.item("searchByCity")->boundingRect());
    };
    const auto postcodeRect = [&fixture] {
        return fixture.item("searchByPostcode")->mapRectToScene(fixture.item("searchByPostcode")->boundingRect());
    };
    QTRY_VERIFY(cityRect().width() > 0 && postcodeRect().width() > 0
                && cityRect().right() <= postcodeRect().left());
    saveScreenshot(window, QStringLiteral("desktop-search-address-query.png"));

    window->resize(390, 720);
    QTRY_COMPARE(window->width(), 390);
    QTRY_VERIFY(!tabs->isVisible());
    QCOMPARE(query->property("text").toString(), QStringLiteral("c"));
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    window->resize(1100, 720);
    QTRY_COMPARE(window->width(), 1100);
    QTRY_VERIFY(tabs->isVisible());
    QTRY_VERIFY(bounds().width() > 0 && bounds().height() > 0
                && QRectF(0, 0, window->width(), window->height()).contains(bounds()));
    QCOMPARE(query->property("text").toString(), QStringLiteral("c"));
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(fixture.item("clearPlaceQuery") && !fixture.item("clearPlaceQuery")->isVisible());
    QVERIFY(query->hasActiveFocus());
    QVERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    QTRY_VERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds()));
}

void SearchHeaderTest::showsPopulatedHistoryOnFirstSearchOpen_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("compact") << 390;
    QTest::newRow("wide") << 1100;
}

void SearchHeaderTest::showsPopulatedHistoryOnFirstSearchOpen()
{
    QFETCH(int, width);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    SearchHeaderWindow fixture(directory, width, 720);
    QVERIFY(fixture.history.record(QStringLiteral("Saved place"), QStringLiteral("Address"), {13, 51}));
    QCOMPARE(fixture.engine.rootObjects().size(), 1);
    QVERIFY(fixture.engine.rootObjects().constFirst()->setProperty(
        "navigationHistory", QVariant::fromValue(&navigation)));
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(searchAction && stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    fixture.openSearch(searchAction, layers);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("searchTabs"));
    waitForLayers(window);

    const auto checkHistory = [&] {
        QPointer<QQuickItem> tabs = fixture.item("searchTabs");
        QPointer<QQuickItem> results = fixture.item("searchResults");
        QVERIFY(tabs && tabs->isVisible());
        QTRY_VERIFY(tabs && tabs->property("currentIndex").toInt() == 2);
        auto *query = fixture.item("placeQuery");
        QTRY_VERIFY((query = fixture.item("placeQuery")) && query->isVisible());
        QCOMPARE(query->property("text").toString(), QString());
        QPointer<QQuickItem> filter;
        QPointer<QQuickItem> source;
        QPointer<QQuickItem> sort;
        QTRY_VERIFY((filter = fixture.item("searchHistoryFilter")) && filter->isVisible());
        QCOMPARE(filter->property("text").toString(), QString());
        QTRY_VERIFY((source = fixture.item("searchHistorySourceFilter")) && source->isVisible() && source->isEnabled());
        QTRY_VERIFY((sort = fixture.item("searchHistorySort")) && sort->isVisible() && sort->isEnabled());
        QVERIFY(filter && source && sort);
        QCOMPARE(source->property("currentIndex").toInt(), 0);
        QCOMPARE(sort->property("currentIndex").toInt(), 0);
        QTRY_VERIFY((results = fixture.item("searchResults")) && results->isVisible()
                    && results->property("count").toInt() == 1);
        QQuickItem *row = nullptr;
        QTRY_VERIFY(results && QMetaObject::invokeMethod(results, "itemAtIndex",
                    Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 0)) && row
                    && row->property("placeTitle").toString() == QStringLiteral("Saved place"));
    };
    // This is the first Search page in this fixture, with a record already present.
    checkHistory();
    if (QTest::currentTestFailed())
        return;
    QPointer<QQuickItem> historyTab = fixture.item("searchHistoryTab");
    QVERIFY(historyTab && historyTab->isVisible() && historyTab->isEnabled());
    QVERIFY(historyTab->width() > 0 && historyTab->height() > 0);
    const QPoint hit = sceneCenter(historyTab);
    QVERIFY(hit.x() >= 0 && hit.x() < window->width()
            && hit.y() >= 0 && hit.y() < window->height());
    QVERIFY(historyTab->contains(historyTab->mapFromScene(hit)));
    for (auto *ancestor = historyTab->parentItem(); ancestor; ancestor = ancestor->parentItem())
        if (ancestor->clip())
            QVERIFY(ancestor->mapRectToScene(ancestor->boundingRect()).contains(hit));
    QSignalSpy clicked(historyTab, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(fixture.tap(historyTab));
    QTRY_COMPARE(clicked.size(), 1);
    checkHistory();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(fixture.tap(fixture.item("searchEverywhere")));
    QTRY_VERIFY(fixture.item("searchTabs")
                && fixture.item("searchTabs")->property("currentIndex").toInt() == 0);
    QVERIFY(historyTab && fixture.tap(historyTab));
    QTRY_COMPARE(clicked.size(), 2);
    QVERIFY(historyTab);
    waitForLayers(window);
    checkHistory();
}

void SearchHeaderTest::opensHistoryFromWhitespaceSearchWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHeaderWindow fixture(directory, 390, 720);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("searchTabs"));
    waitForLayers(window);

    auto *tabs = fixture.item("searchTabs");
    auto *query = fixture.item("placeQuery");
    QVERIFY(fixture.tap(fixture.item("searchCategories")));
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 1);
    QVERIFY(fixture.tap(query));
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("  "));
    QVERIFY(tabs->isVisible());
    QVERIFY(fixture.item("clearPlaceQuery") && fixture.item("clearPlaceQuery")->isVisible());
    auto *historyTab = fixture.item("searchHistoryTab");
    QVERIFY(historyTab && historyTab->isVisible());
    QTRY_VERIFY(historyTab->isEnabled());
    const auto tabBounds = [&] {
        return historyTab->mapRectToItem(tabs, historyTab->boundingRect());
    };
    const auto sceneBounds = [&] {
        return historyTab->mapRectToScene(historyTab->boundingRect());
    };
    QTRY_VERIFY(tabBounds().width() > 0 && tabBounds().height() > 0
                && QRectF(0, 0, tabs->width(), tabs->height()).contains(tabBounds()));
    QTRY_VERIFY(QRectF(0, 0, window->width(), window->height()).contains(sceneBounds()));
    QSignalSpy clicked(historyTab, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(fixture.tap(historyTab));
    QTRY_COMPARE(clicked.size(), 1);
    QTRY_COMPARE(tabs->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(fixture.item("searchHistoryFilter") && fixture.item("searchHistoryFilter")->isVisible());
    QVERIFY(!fixture.item("clearPlaceQuery")->isVisible());
    QVERIFY(tabs->isVisible());
    auto *page = fixture.item("searchPage");
    QVERIFY(page);
    auto *search = page->property("search").value<QObject *>();
    QVERIFY(search);
    QTRY_VERIFY(!search->property("busy").toBool());
    QVERIFY(MapViewTestSupport::waitForFramePresentation(
        window, MapViewTestSupport::FrameRequest::RequestUpdate));
    QCOMPARE(tabs->property("currentIndex").toInt(), 2);
    QVERIFY(query->property("text").toString().isEmpty());
    QVERIFY(fixture.item("searchHistoryFilter")->isVisible());

    auto *list = fixture.item("searchResults");
    auto *message = fixture.item("searchPlaceholder");
    QVERIFY(list && message && message->isVisible());
    QCOMPARE(message->property("text").toString(), QStringLiteral("No history"));
    window->resize(300, 360);
    QTRY_COMPARE(window->size(), QSize(300, 360));
    const auto bounds = [list, message] { return message->mapRectToItem(list, message->boundingRect()); };
    QTRY_VERIFY(list->height() > 0 && bounds().left() >= 0 && bounds().right() <= list->width());
    const auto start = list->mapToScene({list->width() / 2, list->height() * 0.9}).toPoint();
    const auto end = list->mapToScene({list->width() / 2, list->height() * 0.1}).toPoint();
    for (int swipe = 0; swipe < 8 && !list->property("atYEnd").toBool(); ++swipe) {
        QTest::touchEvent(window, fixture.touch).press(0, start, window);
        for (int i = 1; i <= 6; ++i) {
            QTest::qWait(16);
            QTest::touchEvent(window, fixture.touch).move(0, start + (end - start) * i / 6, window);
        }
        QTest::touchEvent(window, fixture.touch).release(0, end, window);
        QTRY_VERIFY(!list->property("moving").toBool());
    }
    QVERIFY(list->property("atYEnd").toBool());
    QVERIFY(bounds().bottom() > 0 && bounds().bottom() <= list->height());

    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([&] { QGuiApplication::setLayoutDirection(originalDirection); });
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtBeginning"));
    auto *source = fixture.item("searchHistorySourceFilter");
    auto *sort = fixture.item("searchHistorySort");
    QVERIFY(source && sort);
    const auto controlBounds = [list](QQuickItem *control) {
        return control->mapRectToItem(list, control->boundingRect());
    };
    QTRY_VERIFY(controlBounds(source).width() > 0 && controlBounds(sort).width() > 0);
    for (auto *control : {source, sort}) {
        const auto rect = controlBounds(control);
        QVERIFY(rect.left() >= 0 && rect.right() <= list->width());
    }
}

void SearchHeaderTest::clearsCompactSearchQueryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHeaderWindow fixture(directory, 390, 720);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("searchTabs"));
    waitForLayers(window);
    auto *query = fixture.item("placeQuery");
    auto *tabs = fixture.item("searchTabs");
    auto *clear = fixture.item("clearPlaceQuery");
    QVERIFY(clear && !clear->isVisible());
    QVERIFY(tabs->isVisible());

    for (const auto &tab : {qMakePair("searchCategories", 1), qMakePair("searchAddress", 3)}) {
        auto *target = fixture.item(tab.first);
        QVERIFY(target);
        QSignalSpy clicked(target, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        QVERIFY(fixture.tap(target));
        if (tabs->property("currentIndex").toInt() != tab.second) {
            qWarning() << "tab touch" << tab.first << "clicked" << clicked.size()
                       << "point" << sceneCenter(target) << "window active" << window->isActive();
            const QPointF point = sceneCenter(target);
            for (auto *hit = window->contentItem(); hit;) {
                qWarning() << "hit chain" << hit << hit->objectName() << hit->size();
                const auto local = hit->mapFromScene(point);
                hit = hit->childAt(local.x(), local.y());
            }
            for (auto *parent = target; parent; parent = parent->parentItem())
                qWarning() << "target ancestry" << parent << parent->objectName()
                           << parent->position() << parent->size() << parent->clip();
            QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
            QTest::qWait(500);
            auto *searchState = fixture.item("searchPage")->property("search").value<QObject *>();
            qInfo() << "settled tab" << tab.first << "index" << tabs->property("currentIndex")
                    << "mode" << searchState->property("addressMode") << "focus" << window->activeFocusItem()
                    << "checked" << target->property("checked")
                    << "categories checked" << fixture.item("searchCategories")->property("checked");
            saveScreenshot(window, QStringLiteral("tab-index-failure.png"));
        }
        QTRY_COMPARE(tabs->property("currentIndex").toInt(), tab.second);
        QVERIFY(fixture.tap(query));
        QTRY_VERIFY(query->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_C);
        QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
        QTRY_VERIFY(!tabs->isVisible());
        QTRY_VERIFY(clear->isVisible());
        auto *accessibleClear = QAccessible::queryAccessibleInterface(clear);
        QVERIFY(accessibleClear);
        QCOMPARE(accessibleClear->role(), QAccessible::Button);
        QCOMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search query"));
        {
            class ClearTranslator final : public QTranslator {
            public:
                QString translate(const char *, const char *source, const char *, int) const override {
                    return QByteArray(source) == "Clear search query" ? QStringLiteral("Suchanfrage löschen") : QString();
                }
                bool isEmpty() const override { return false; }
            } translator;
            QVERIFY(QCoreApplication::installTranslator(&translator));
            const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
            fixture.engine.retranslate();
            QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Suchanfrage löschen"));
        }
        fixture.engine.retranslate();
        QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search query"));
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(clear->hasActiveFocus());
        saveScreenshot(window, QStringLiteral("phone-search-query-%1.png").arg(tab.second));
        QVERIFY(accessibleClear->actionInterface());
        QVERIFY(accessibleClear->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
        accessibleClear->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QTRY_VERIFY(query->property("text").toString().isEmpty());
        QTRY_VERIFY(query->hasActiveFocus());
        QTRY_VERIFY(tabs->isVisible());
        QVERIFY(!clear->isVisible());
        QCOMPARE(tabs->property("currentIndex").toInt(), tab.second);
        saveScreenshot(window, QStringLiteral("phone-search-query-cleared-%1.png").arg(tab.second));
        if (tab.second == 1) {
            QTest::keyClick(window, Qt::Key_C);
            QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
            QTRY_VERIFY(!tabs->isVisible());
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Backspace);
            QTRY_VERIFY(query->property("text").toString().isEmpty());
            QTRY_VERIFY(tabs->isVisible());
            QCOMPARE(tabs->property("currentIndex").toInt(), tab.second);
        }
    }

    // The compact clear control must also be operable after keyboard focus.
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(clear->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(query->hasActiveFocus());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *page = query->parentItem();
    while (page && page->metaObject()->indexOfSignal("closeRequested()") < 0)
        page = page->parentItem();
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(searchAction, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("searchTabs"));
    waitForLayers(window);
    query = fixture.item("placeQuery");
    tabs = fixture.item("searchTabs");
    clear = fixture.item("clearPlaceQuery");
    QVERIFY(query && tabs && clear);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QTRY_VERIFY(!tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
    QTRY_VERIFY(clear->isVisible());
    QVERIFY(fixture.tap(clear));
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_C);
    QTest::keyClick(window, Qt::Key_A);
    QTest::keyClick(window, Qt::Key_F);
    QTest::keyClick(window, Qt::Key_E);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_VERIFY(!tabs->isVisible());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_VERIFY(query->property("text").toString().isEmpty());
    QTRY_VERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());
    QVERIFY(query->hasActiveFocus());
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);

    auto *searchPage = fixture.item("searchPage");
    QVERIFY(searchPage);
    auto *search = searchPage->property("search").value<QObject *>();
    QVERIFY(search);
    {
        const auto direction = QGuiApplication::layoutDirection();
        QVERIFY(search->setProperty("query", QStringLiteral("a long place query that fills the search field")));
        qInfo() << "application layout direction" << direction;
        saveScreenshot(window, direction == Qt::RightToLeft ? QStringLiteral("place-clear-rtl.png")
                                                           : QStringLiteral("place-clear-ltr.png"));
        for (const bool right : {false, true}) {
            QVERIFY(search->setProperty("query", QStringLiteral("a long place query that fills the search field")));
            QTRY_VERIFY(clear->isVisible());
            ClearActionGeometry::tapEdge(window, fixture.touch, clear, right);
            QVERIFY(!QTest::currentTestFailed());
            QTRY_VERIFY(query->property("text").toString().isEmpty());
            QTRY_VERIFY(query->hasActiveFocus());
            QVERIFY(!clear->isVisible());
            QTest::qWait(300);
            QVERIFY(!clear->isVisible());
        }
        QVERIFY(search->setProperty("query", QStringLiteral("a long place query that fills the search field")));
        QTRY_VERIFY(clear->isVisible());
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        ClearActionGeometry::verify(window, query, clear, false, direction == Qt::RightToLeft);
        QTest::qWait(300);
        ClearActionGeometry::verify(window, query, clear, false, direction == Qt::RightToLeft);
        QVERIFY(!QTest::currentTestFailed());
        QVERIFY(search->setProperty("query", QString()));
    }

    window->setWidth(1100);
    QTRY_COMPARE(window->width(), 1100);
    QTest::keyClick(window, Qt::Key_C);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
    QVERIFY(tabs->isVisible());
    QVERIFY(!clear->isVisible());

    auto *firstTab = fixture.item("searchEverywhere");
    auto *lastTab = fixture.item("searchAddress");
    QVERIFY(firstTab && lastTab && firstTab->isVisible() && lastTab->isVisible());
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([&] { QGuiApplication::setLayoutDirection(originalDirection); });
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        const auto bounds = [tabs](QQuickItem *child) {
            return child->mapRectToItem(tabs, QRectF(0, 0, child->width(), child->height()));
        };
        // Wait for actual child placement, not merely the mirroring property.
        QTRY_VERIFY(direction == Qt::LeftToRight
                        ? bounds(firstTab).center().x() < bounds(lastTab).center().x()
                        : bounds(firstTab).center().x() > bounds(lastTab).center().x());
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        const QRectF tabBarBounds(0, 0, tabs->width(), tabs->height());
        for (auto *child : {firstTab, lastTab}) {
            const auto rect = bounds(child);
            QVERIFY(rect.width() > 0 && rect.height() > 0);
            QVERIFY(tabBarBounds.contains(rect));
        }
        const auto sceneBounds = tabs->mapRectToScene(tabBarBounds);
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(sceneBounds));
    }
}
