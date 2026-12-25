#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

using namespace MapViewTestSupport;

namespace {

class SearchHeaderWindow
{
public:
    SearchHeaderWindow(const QTemporaryDir &directory, int width, int height,
                       ApplicationProfiles *profiles = nullptr)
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

    SearchHistory history;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QPointingDevice *touch = QTest::createTouchDevice();
    const int width;
};

} // namespace

void MapViewTest::preservesAddressQueryOnTouchReopen_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("compact") << 390;
    QTest::newRow("wide") << 1100;
}

void MapViewTest::preservesAddressQueryOnTouchReopen()
{
    QFETCH(int, width);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHeaderWindow fixture(directory, width, 720);
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;

    const auto findAction = [](QQuickItem *root, QObject *action) {
        std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *parent) -> QQuickItem * {
            if (parent->isVisible() && parent->property("action").value<QObject *>() == action
                && parent->width() > 0 && parent->height() > 0)
                return parent;
            for (auto *child : parent->childItems())
                if (auto *match = find(child))
                    return match;
            return nullptr;
        };
        return find(root);
    };
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    const auto openSearch = [&] {
        auto *button = fixture.item("compactAction-searchAction");
        if (!button || !button->isVisible())
            button = findAction(window->contentItem(), searchAction);
        QVERIFY(fixture.tap(button));
        QTRY_COMPARE(layers->property("depth").toInt(), 2);
        QTRY_VERIFY(fixture.item("placeQuery") && fixture.item("placeQuery")->isVisible());
        waitForLayers(window);
    };
    openSearch();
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
    QTRY_VERIFY((closeButton = findAction(window->contentItem(), closeAction)));
    QVERIFY(fixture.tap(closeButton));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    openSearch();
    if (QTest::currentTestFailed())
        return;
    query = fixture.item("placeQuery");
    tabs = fixture.item("searchTabs");
    QVERIFY(query && tabs);
    QTRY_COMPARE(query->property("text").toString(), QStringLiteral("cafe"));
    QTRY_COMPARE(tabs->isVisible(), width == 1100);
    QCOMPARE(tabs->property("currentIndex").toInt(), 3);
}

void MapViewTest::clearsWideSearchHeaderAfterReopen()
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

void MapViewTest::opensWideSearchHeaderWithinWindow()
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

void MapViewTest::opensHistoryFromWhitespaceSearchWithTouch()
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
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    QVERIFY(frame.isValid());
    window->requestUpdate();
    QTRY_VERIFY(!frame.isEmpty());
    QCOMPARE(tabs->property("currentIndex").toInt(), 2);
    QVERIFY(query->property("text").toString().isEmpty());
    QVERIFY(fixture.item("searchHistoryFilter")->isVisible());
}

void MapViewTest::clearsCompactSearchQueryWithTouch()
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
        QVERIFY(fixture.tap(fixture.item(tab.first)));
        QTRY_COMPARE(tabs->property("currentIndex").toInt(), tab.second);
        QVERIFY(fixture.tap(query));
        QTRY_VERIFY(query->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_C);
        QTRY_COMPARE(query->property("text").toString(), QStringLiteral("c"));
        QTRY_VERIFY(!tabs->isVisible());
        QTRY_VERIFY(clear->isVisible());
        auto *accessibleClear = QAccessible::queryAccessibleInterface(clear);
        QVERIFY(accessibleClear);
        QCOMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search query"));
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(clear->hasActiveFocus());
        saveScreenshot(window, QStringLiteral("phone-search-query-%1.png").arg(tab.second));
        QVERIFY(fixture.tap(clear));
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
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY(!frame.isEmpty());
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
