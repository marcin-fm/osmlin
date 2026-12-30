#include <OsmAndCore/QtExtensions.h>

#include "history/SearchHistoryTest.h"
#include "MapViewTest.h"
#include "SearchMapWindow.h"
#include "SearchTestSupport.h"
#include "map/MapView.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "location/MapLocation.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "search/MapSearch.h"
#include "search/NavigationHistoryRecorder.h"
#include "search/SearchHistory.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

namespace {
void seedNavigationAndTrack(SearchHistory &navigation, const QTemporaryDir &directory)
{
    QVERIFY(navigation.record(QStringLiteral("NavigationOnly"), {}, {13, 51}));
    QFile trackFile(directory.filePath(QStringLiteral("Deleted.gpx")));
    QVERIFY(trackFile.open(QIODevice::WriteOnly));
    QVERIFY(trackFile.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test</name><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
    trackFile.close();
}

void checkHistoryLabels(QQuickWindow *window)
{
    auto *searchPage = window->findChild<QObject *>(QStringLiteral("searchPage"));
    QVERIFY(searchPage);
    QVariant resolvedCategory;
    const QVariant resolvedAddress = QVariantMap{{QStringLiteral("historyResolvedAddress"), true},
                                                 {QStringLiteral("historyPointType"), QStringLiteral("location")}};
    auto *historyState = searchPage->findChild<QObject *>(QStringLiteral("searchHistoryState"));
    QVERIFY(historyState);
    QVERIFY(QMetaObject::invokeMethod(historyState, "categoryName", Q_RETURN_ARG(QVariant, resolvedCategory),
                                      Q_ARG(QVariant, resolvedAddress)));
    QCOMPARE(resolvedCategory.toString(), QStringLiteral("Address"));
    const auto historyLabel = [historyState](const QVariantMap &row) {
        QVariant result;
        if (!QMetaObject::invokeMethod(historyState, "categoryName", Q_RETURN_ARG(QVariant, result),
                                       Q_ARG(QVariant, row)))
            return QStringLiteral("<invoke failed>");
        return result.toString();
    };
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("sustenance")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Food"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("unknown_category")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Food"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("shop")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("cafe")},
                           {QStringLiteral("historyPointType"), QStringLiteral("poi")}}),
             QStringLiteral("Store"));
    QCOMPARE(historyLabel({{QStringLiteral("historyPoiCategoryKey"), QStringLiteral("unknown_category")},
                           {QStringLiteral("historyPoiSubtypeKey"), QStringLiteral("unknown_type")},
                           {QStringLiteral("historyPointType"), QStringLiteral("favorite")}}),
             QStringLiteral("Favorite"));
}

void chooseHistorySource(QQuickWindow *window, QPointingDevice *touch, QPointer<QQuickItem> sourceFilter, int index)
{
    QVERIFY(sourceFilter && sourceFilter->isVisible());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("searchHistorySourceFilter")), sourceFilter.data());
    QPointer<QObject> sourcePopup = sourceFilter->property("popup").value<QObject *>();
    QVERIFY(sourcePopup);
    const auto filterCenter = sceneCenter(sourceFilter);
    QTest::touchEvent(window, touch).press(0, filterCenter, window);
    QTest::touchEvent(window, touch).release(0, filterCenter, window);
    // A visible popup can still be entering; Breeze does not accept
    // touches on its delegates until the opening transition finishes.
    QTRY_VERIFY(sourcePopup && sourcePopup->property("opened").toBool());
    auto *choices = sourcePopup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *choice = sceneItem(choices, QStringLiteral("searchHistorySourceChoice-%1").arg(index));
    QTRY_VERIFY(choice && choice->isVisible());
    QSignalSpy clicked(choice, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    const auto position = sceneCenter(choice);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(clicked.size(), 1);
    QTRY_VERIFY(sourceFilter && sourceFilter->property("currentIndex").toInt() == index);
    QTRY_VERIFY(sourcePopup && !sourcePopup->property("visible").toBool());
}
}

void StartupSearchScenariosTest::historySortLocationAvailability()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QVERIFY(history.record(QStringLiteral("NearFix"), {}, {13, 51}));
    QVERIFY(history.record(QStringLiteral("NearMap"), {}, {24.159547, 56.92607}));
    QVERIFY(history.record(QStringLiteral("Recent"), {}, {-40, 0}));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)},
                        {QStringLiteral("location"), QVariant::fromValue(&location)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    fixture.map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_COMPARE(fixture.map->openedMaps(), QList<QUrl>{testMap()});
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab")));
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab"))));
    waitForLayers(window);
    auto *sort = sceneItem(window->contentItem(), QStringLiteral("searchHistorySort"));
    auto *list = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    auto *fallback = sceneItem(window->contentItem(), QStringLiteral("searchHistoryLocationSortFallback"));
    QVERIFY(sort && list && fallback);
    QTRY_COMPARE(list->property("count").toInt(), 3);
    const auto titleAt = [list](int index) {
        QQuickItem *row = nullptr;
        if (!QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, index))
            || !row || !row->isVisible())
            return QString();
        return row->property("placeTitle").toString();
    };
    const auto choose = [window, touch, sort](int index) {
        const auto position = sceneCenter(sort);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        auto *popup = sort->property("popup").value<QObject *>();
        QTRY_VERIFY(popup && popup->property("opened").toBool());
        auto *choices = popup->property("contentItem").value<QQuickItem *>();
        auto *choice = sceneItem(choices, QStringLiteral("searchHistorySortChoice-%1").arg(index));
        QTRY_VERIFY(choice && choice->isVisible());
        QVERIFY(CheckedTouch::tapControl(window, touch, choice));
        QTRY_COMPARE(sort->property("currentIndex").toInt(), index);
    };
    QTRY_COMPARE(titleAt(0), QStringLiteral("Recent"));
    choose(1);
    QTRY_VERIFY(fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("Recent"));
    location.beginSimulation();
    location.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(51, 13), QDateTime::currentDateTimeUtc()));
    QTRY_VERIFY(location.coordinate().isValid());
    QVERIFY(!location.deviceCoordinate().isValid());
    QVERIFY(fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("Recent"));
    location.endSimulation();
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report(QPointF(13, 51), 1, 10, 0);
    QTRY_VERIFY(location.deviceCoordinate().isValid());
    QTRY_VERIFY(!fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("NearFix"));
    fixture.map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(QLineF(fixture.map->center(), QPointF(24.159547, 56.92607)).length() < 0.00001);
    choose(2);
    QTRY_VERIFY(!fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("NearMap"));
    choose(0);
    QTRY_COMPARE(titleAt(0), QStringLiteral("Recent"));
    choose(1);
    QTRY_COMPARE(titleAt(0), QStringLiteral("NearFix"));
    location.clearLostFix();
    QTRY_VERIFY(!location.coordinate().isValid());
    QVERIFY(location.deviceCoordinate().isValid());
    QVERIFY(!fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("NearFix"));
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report(QPointF(24.159547, 56.92607), 2, 10, 0);
    QTRY_VERIFY(location.coordinate().isValid());
    QTRY_VERIFY(!fallback->isVisible());
    QTRY_COMPARE(titleAt(0), QStringLiteral("NearMap"));
}

void StartupSearchScenariosTest::reopensSearchHistoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation-history.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    seedNavigationAndTrack(navigation, directory);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.path());
    QCOMPARE(tracks.count(), 1);
    auto *positionSource = new TestPositionSource;
    MapLocation location(positionSource);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                 {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showNormal();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QCOMPARE(window->width(), 390);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    map->search()->clearRecentCategories();

    const QJsonObject deletedTrack{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Deleted.gpx"}, {"objectType", "GPX_TRACK"},
        {"alternateName", "Old trail"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedTrack}));

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY2(item && item->isVisible(), qPrintable(name));
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto openSearch = [window] {
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab")));
        waitForLayers(window);
    };
    const auto selectHistory = [window, &tap] {
        auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearPlaceQuery"));
        QVERIFY(clear);
        if (clear->isVisible())
            tap(QStringLiteral("clearPlaceQuery"));
        auto *tab = sceneItem(window->contentItem(), QStringLiteral("searchHistoryTab"));
        QTRY_VERIFY(tab && tab->isVisible());
        tap(QStringLiteral("searchHistoryTab"));
    };
    openSearch();
    checkHistoryLabels(window);
    if (QTest::currentTestFailed())
        return;
    selectHistory();
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    auto *historyList = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    tap(QStringLiteral("searchHistoryFilter"));
    QPointer<QQuickItem> historyFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistoryFilter"));
    QVERIFY(historyFilter);
    QVERIFY(historyFilter->hasActiveFocus());
    QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    QString typed;
    for (const auto letter : {Qt::Key_O, Qt::Key_L, Qt::Key_D}) {
        QTest::keyClick(window, letter);
        typed.append(QChar(ushort(letter)).toLower());
        QVERIFY(historyFilter);
        QCOMPARE(historyFilter->property("text").toString().toLower(), typed);
        QVERIFY(historyFilter->hasActiveFocus());
        QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    }
    QTRY_COMPARE(historyList->property("count").toInt(), 1);
    QVERIFY(waitForFramePresentation(window));
    QCOMPARE(historyList->property("count").toInt(), 1);
    QVERIFY(historyFilter);
    QVERIFY(historyFilter->hasActiveFocus());
    QCOMPARE(historyFilter->property("text").toString().toLower(), QStringLiteral("old"));
    QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(historyList, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, 0)) && result && result->isVisible()
                && result->property("historyAlternateName").toString() == QStringLiteral("Old trail"));
    auto *alternateLabel = sceneItem(result, QStringLiteral("searchResultDetail"));
    QVERIFY(alternateLabel);
    saveScreenshot(window, QStringLiteral("phone-search-history-alternate-name.png"));
    QTRY_VERIFY(alternateLabel->isVisible());
    QVERIFY(alternateLabel->property("text").toString().contains(QStringLiteral("Old trail")));
    QTest::keyClick(window, Qt::Key_Z);
    QVERIFY(historyFilter);
    QCOMPARE(historyFilter->property("text").toString().toLower(), QStringLiteral("oldz"));
    QVERIFY(historyFilter->hasActiveFocus());
    QTRY_COMPARE(historyList->property("count").toInt(), 0);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchPlaceholder"))
                && sceneItem(window->contentItem(), QStringLiteral("searchPlaceholder"))->isVisible());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("searchPlaceholder"))->property("text").toString(),
             QStringLiteral("No matches in history"));
    saveScreenshot(window, QStringLiteral("phone-search-history-no-matches.png"));
    QVERIFY(waitForFramePresentation(window));
    QCOMPARE(historyList->property("count").toInt(), 0);
    QVERIFY(historyFilter);
    QVERIFY(historyFilter->hasActiveFocus());
    QCOMPARE(historyFilter->property("text").toString().toLower(), QStringLiteral("oldz"));
    QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    QTest::keyClick(window, Qt::Key_Backspace);
    QVERIFY(historyFilter);
    QCOMPARE(historyFilter->property("text").toString().toLower(), QStringLiteral("old"));
    QVERIFY(historyFilter->hasActiveFocus());
    QTRY_COMPARE(historyList->property("count").toInt(), 1);
    QVERIFY(waitForFramePresentation(window));
    QCOMPARE(historyList->property("count").toInt(), 1);
    QVERIFY(historyFilter);
    QVERIFY(historyFilter->hasActiveFocus());
    QCOMPARE(historyFilter->property("text").toString().toLower(), QStringLiteral("old"));
    QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    auto *historyClear = sceneItem(historyFilter, QStringLiteral("clearSearchAction"));
    QVERIFY(historyClear && historyClear->isVisible());
    // Every pointer must reach the visible button, including its outer edge.
    for (const bool mouse : {false, true}) {
        for (const qreal x : {0.15, 0.5, 0.85}) {
            QVERIFY(historyFilter);
            historyFilter->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            for (const auto letter : {Qt::Key_O, Qt::Key_L, Qt::Key_D})
                QTest::keyClick(window, letter);
            QTRY_COMPARE(historyList->property("count").toInt(), 1);
            historyClear = sceneItem(historyFilter, QStringLiteral("clearSearchAction"));
            QTRY_VERIFY(historyClear && historyClear->isVisible());
            QSignalSpy clicked(historyClear, SIGNAL(clicked()));
            const QPoint position = historyClear->mapToScene(QPointF(historyClear->width() * x, historyClear->height() / 2)).toPoint();
            if (mouse) {
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position);
            } else {
                QTest::touchEvent(window, touch).press(0, position, window);
                QTest::touchEvent(window, touch).release(0, position, window);
            }
            QTRY_COMPARE(clicked.size(), 1);
            QTRY_COMPARE(historyList->property("count").toInt(), 2);
            QVERIFY(historyFilter->hasActiveFocus());
            QCOMPARE(historyFilter->property("text").toString(), QString());
            QCOMPARE(history.rowCount(), 1);
        }
    }
    QTRY_COMPARE(historyList->property("count").toInt(), 2);
    QVERIFY(waitForFramePresentation(window));
    QCOMPARE(historyList->property("count").toInt(), 2);
    QVERIFY(historyFilter);
    QVERIFY(historyFilter->hasActiveFocus());
    QCOMPARE(historyList->property("currentIndex").toInt(), -1);
    QCOMPARE(historyFilter->property("text").toString(), QString());
    // A fully scrolled-away filter must dismiss its mobile cursor handles.
    const auto filterTop = historyFilter->mapToItem(historyList, QPointF()).y();
    QVERIFY(historyList->setProperty("contentY", historyList->property("contentY").toReal()
                                     + filterTop + historyFilter->height() + 1));
    QTRY_VERIFY(!historyFilter->hasActiveFocus());
    QVERIFY(QMetaObject::invokeMethod(historyList, "positionViewAtBeginning"));
    QVERIFY(!historyFilter->hasActiveFocus());
    tap(QStringLiteral("searchHistoryFilter"));
    QTRY_VERIFY(historyFilter->hasActiveFocus());
    auto *historyMainQuery = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    QVERIFY(historyMainQuery && historyMainQuery->isVisible());
    tap(QStringLiteral("placeQuery"));
    QTRY_VERIFY(historyMainQuery->hasActiveFocus());
    QVERIFY(historyFilter);
    QVERIFY(!historyFilter->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(historyList->property("currentIndex").toInt(), 0);
    QTRY_VERIFY(historyList->property("currentItem").value<QQuickItem *>()
                && historyList->property("currentItem").value<QQuickItem *>()->hasActiveFocus());
    // Keyboard navigation may scroll the header away; bring the controls back
    // into the viewport before exercising their touch targets.
    QVERIFY(QMetaObject::invokeMethod(historyList, "positionViewAtBeginning"));
    QPointer<QQuickItem> sourceFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistorySourceFilter"));
    QVERIFY(sourceFilter && sourceFilter->isVisible());
    QTRY_VERIFY(historyList->boundingRect().contains(sourceFilter->mapRectToItem(historyList, sourceFilter->boundingRect())));
    QVERIFY(waitForFramePresentation(window));
    saveScreenshot(window, QStringLiteral("phone-search-history-source-filter.png"));
    chooseHistorySource(window, touch, sourceFilter, 2);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    history.setEnabled(false);
    QTRY_VERIFY(!sourceFilter->isEnabled());
    history.setEnabled(true);
    QTRY_VERIFY(sourceFilter->isEnabled());
    QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QQuickItem *selectedRow = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(historyList, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, selectedRow),
                                         Q_ARG(int, 0)) && selectedRow && selectedRow->isVisible());
    QCOMPARE(selectedRow->property("placeTitle").toString(), QStringLiteral("NavigationOnly"));
    QVERIFY(selectedRow->property("placeTitle").toString() != QStringLiteral("Deleted.gpx"));
    chooseHistorySource(window, touch, sourceFilter, 1);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    navigation.setEnabled(false);
    QTRY_VERIFY(!sourceFilter->isEnabled());
    navigation.setEnabled(true);
    QTRY_VERIFY(sourceFilter->isEnabled());
    QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), 1);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    selectedRow = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(historyList, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, selectedRow),
                                         Q_ARG(int, 0)) && selectedRow && selectedRow->isVisible()
                && selectedRow->property("placeTitle").toString() != QStringLiteral("NavigationOnly"));
    QCOMPARE(selectedRow->property("historyAlternateName").toString(), QStringLiteral("Old trail"));
    auto *closeSearch = window->findChild<QObject *>(QStringLiteral("closeSearchAction"));
    QVERIFY(closeSearch && QMetaObject::invokeMethod(closeSearch, "trigger"));
    waitForLayers(window);
    openSearch();
    selectHistory();
    historyList = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    sourceFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistorySourceFilter"));
    QVERIFY(historyList && sourceFilter);
    QTRY_COMPARE(sourceFilter->property("currentIndex").toInt(), 0);
    QTRY_COMPARE(historyList->property("count").toInt(), 2);
    chooseHistorySource(window, touch, sourceFilter, 0);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    auto *categoryFilter = sceneItem(window->contentItem(), QStringLiteral("searchHistoryCategory"));
    QVERIFY(categoryFilter && categoryFilter->isVisible());
    const auto firstCategory = QStringLiteral("searchHistoryCategoryChoice-0");
    const auto secondCategory = QStringLiteral("searchHistoryCategoryChoice-1");
    const auto categoryChecked = [categoryFilter](const QString &name, bool expected) {
        const auto *button = sceneItem(categoryFilter, name);
        return button && button->property("checked").toBool() == expected;
    };
    QTRY_VERIFY(categoryChecked(firstCategory, false));
    QTRY_VERIFY(categoryChecked(secondCategory, false));
    // The source change recreates Flow delegates; wait for its layout before tapping.
    const auto categoriesLaidOut = [&] {
        auto *first = sceneItem(categoryFilter, firstCategory);
        auto *second = sceneItem(categoryFilter, secondCategory);
        if (!first || !second || !first->isVisible() || !second->isVisible()
            || first->width() <= 0 || first->height() <= 0
            || second->width() <= 0 || second->height() <= 0)
            return false;
        const auto firstBounds = first->mapRectToScene(first->boundingRect());
        const auto secondBounds = second->mapRectToScene(second->boundingRect());
        return !firstBounds.intersects(secondBounds);
    };
    QTRY_VERIFY(categoriesLaidOut());
    waitForLayers(window);
    tap(firstCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QTRY_VERIFY(categoryChecked(firstCategory, true));
    QTRY_VERIFY(categoryChecked(secondCategory, false));
    tap(secondCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QTRY_VERIFY(categoryChecked(firstCategory, true));
    QTRY_VERIFY(categoryChecked(secondCategory, true));
    saveScreenshot(window, QStringLiteral("phone-search-history-multiple-categories.png"));
    tap(firstCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QTRY_VERIFY(categoryChecked(firstCategory, false));
    QTRY_VERIFY(categoryChecked(secondCategory, true));
    tap(secondCategory);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QTRY_VERIFY(categoryChecked(secondCategory, false));
    auto *sort = sceneItem(window->contentItem(), QStringLiteral("searchHistorySort"));
    QVERIFY(sort && sort->isVisible());
    auto *sortPopup = sort->property("popup").value<QObject *>();
    QVERIFY(sortPopup);
    tap(QStringLiteral("searchHistorySort"));
    QTRY_VERIFY(sortPopup->property("opened").toBool());
    auto *sortChoices = sortPopup->property("contentItem").value<QQuickItem *>();
    QVERIFY(sortChoices);
    auto *locationChoice = sceneItem(sortChoices, QStringLiteral("searchHistorySortChoice-1"));
    QTRY_VERIFY(locationChoice && locationChoice->isVisible());
    const auto locationPosition = sceneCenter(locationChoice);
    QTest::touchEvent(window, touch).press(0, locationPosition, window);
    QTest::touchEvent(window, touch).release(0, locationPosition, window);
    QTRY_COMPARE(sort->property("currentIndex").toInt(), 1);
    auto *fallback = sceneItem(window->contentItem(), QStringLiteral("searchHistoryLocationSortFallback"));
    QTRY_VERIFY(fallback && fallback->isVisible());
    QCOMPARE(fallback->property("text").toString(), QStringLiteral("Location unavailable. Showing recent history."));
    positionSource->report(QPointF(13, 51), 1, 10, 0);
    QTRY_VERIFY(location.deviceCoordinate().isValid());
    QTRY_VERIFY(!fallback->isVisible());
    tap(QStringLiteral("searchHistorySort"));
    QTRY_VERIFY(sortPopup->property("opened").toBool());
    auto *mapCenterChoice = sceneItem(sortChoices, QStringLiteral("searchHistorySortChoice-2"));
    QTRY_VERIFY(mapCenterChoice && mapCenterChoice->isVisible());
    const auto sortPosition = sceneCenter(mapCenterChoice);
    QTest::touchEvent(window, touch).press(0, sortPosition, window);
    QTest::touchEvent(window, touch).release(0, sortPosition, window);
    QTRY_COMPARE(sort->property("currentIndex").toInt(), 2);
    QTRY_VERIFY(!sortPopup->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-search-history-distance-sort.png"));
    history.setEnabled(false);
    QTRY_VERIFY(sourceFilter && !sourceFilter->isEnabled());
    QTRY_VERIFY(sourceFilter && sourceFilter->property("currentIndex").toInt() == 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    history.setEnabled(true);
    QTRY_VERIFY(sourceFilter && sourceFilter->property("currentIndex").toInt() == 0);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    QVERIFY(navigation.clear());
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 1);
    QVERIFY(navigation.record(QStringLiteral("NavigationOnly"), {}, {13, 51}));
    selectHistory();
    map->search()->setQuery(QStringLiteral("Z"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setCategory(QStringLiteral("sustenance"));
    QCOMPARE(map->search()->category(), QStringLiteral("sustenance"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setQuery(QStringLiteral("N"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setCategory({});
    map->search()->setQuery(QStringLiteral("NavigationOnly"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    navigation.setEnabled(false);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    navigation.setEnabled(true);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    map->search()->setQuery(QStringLiteral("Deleted"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("openTrackAnalysis")));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeTrackOverviewAction"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("Deleted.gpx"))));
    QCOMPARE(tracks.rowForFile(QStringLiteral("Deleted.gpx")), 0);
    QCOMPARE(tracks.existingRowForFile(QStringLiteral("Deleted.gpx")), -1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))
                && sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-track-history.png"));
    QCOMPARE(history.count(), 1);
    auto *notice = window->findChild<QObject *>(QStringLiteral("historySourceNotice"));
    QVERIFY(notice);
    QVERIFY(QMetaObject::invokeMethod(notice, "close"));
    const QJsonObject deletedDownload{{"latitude", 0.0}, {"longitude", 0.0},
        {"pointDescription", "location#MissingDownload"}, {"objectType", "INDEX_ITEM"},
        {"lastAccessedTime", qint64(1700000000001)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedDownload}));
    map->search()->setQuery(QStringLiteral("MissingDownload"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))
                && sceneItem(window->contentItem(), QStringLiteral("historySourceNoticeMessage"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-download-history.png"));
    QCOMPARE(history.count(), 2);
    QVERIFY(QMetaObject::invokeMethod(notice, "close"));
    const QJsonObject deletedFavorite{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "favorite#MissingFavorite"}, {"objectType", "FAVORITE"},
        {"lastAccessedTime", qint64(1700000000002)}, {"source", "SEARCH"}};
    QVERIFY(history.importBackup(QJsonArray{deletedFavorite}));
    map->search()->setQuery(QStringLiteral("MissingFavorite"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))
                && sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-stale-favorite-history.png"));
    QCOMPARE(history.count(), 3);
    QVERIFY(history.clear());
    QVERIFY(navigation.clear());
    const QJsonObject savedPoi{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "poi#SavedCafe"}, {"objectType", "POI"},
        {"poiSubtypeKey", "cafe"}, {"openingHours", "24/7"},
        {"lastAccessedTime", qint64(1700000000002)}, {"source", "SEARCH"}};
    QJsonObject stalePoi = savedPoi;
    stalePoi.insert(QStringLiteral("pointDescription"), QStringLiteral("poi#StaleCafe"));
    stalePoi.insert(QStringLiteral("osmId"), qint64(987654321));
    QVERIFY(history.importBackup(QJsonArray{savedPoi, stalePoi}));
    SearchHistory reloadedPois(directory.filePath(QStringLiteral("search-history.json")));
    QCOMPARE(reloadedPois.count(), 2);
    for (const auto &row : reloadedPois.filteredHistory(nullptr, {})) {
        const auto details = row.toMap().value(QStringLiteral("historyPoiDetails")).toMap();
        QCOMPARE(details.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
        QVERIFY(!details.contains(QStringLiteral("id")));
    }
    waitForLayers(window);
    openSearch();
    selectHistory();
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    tap(QStringLiteral("searchHistoryEntry"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))
                && sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))->isVisible());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("poiOpeningHours"))->property("text").toString().contains(QStringLiteral("24/7")));
    QVERIFY(history.clear());
    waitForLayers(window);
    openSearch();
    map->search()->setQuery(QStringLiteral("56.95, 24.1"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    tap(QStringLiteral("searchResult"));
    QTRY_COMPARE(history.rowCount(), 1);
    waitForLayers(window);

    openSearch();
    QCOMPARE(map->search()->query(), QStringLiteral("56.95, 24.1"));
    selectHistory();
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    const auto matches = history.matching(QStringLiteral("56.95"));
    QCOMPARE(matches.size(), 1);
    const auto selected = matches.first().toMap();
    const auto token = selected.value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!token.isEmpty());
    const auto sameEntry = [&] {
        const auto current = history.matching(QStringLiteral("56.95"));
        return current.size() == 1
            && current.first().toMap().value(QStringLiteral("historyEntryToken")).toString() == token
            && current.first().toMap().value(QStringLiteral("title")) == selected.value(QStringLiteral("title"))
            && current.first().toMap().value(QStringLiteral("location")) == selected.value(QStringLiteral("location"));
    };
    const auto frequency = [&] {
        return history.backupEntries().first().toObject().value("intervalValues").toString()
            .section(u',', 0, 0).toDouble();
    };
    QVERIFY(sameEntry());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry"))->property("placeTitle").toString(),
             selected.value(QStringLiteral("title")).toString());
    const auto beforeHistorySelection = frequency();
    saveScreenshot(window, QStringLiteral("phone-search-history.png"));
    tap(QStringLiteral("searchHistoryEntry"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("searchHistoryEntry")));
    QCOMPARE(history.rowCount(), 1);
    QTRY_VERIFY(frequency() > beforeHistorySelection);
    QVERIFY(sameEntry());
    auto *historyPanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(historyPanel);
    QVERIFY(historyPanel->property("historical").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("historyPlaceWarning"))->isVisible());
    QCOMPARE(historyPanel->property("detail").toString(), history.data(history.index(0),
             history.roleNames().key("placeDetail")).toString());
    waitForLayers(window);
    tap(QStringLiteral("closePlace"));
    QTRY_VERIFY(!historyPanel->isVisible());

    openSearch();
    map->search()->setQuery(QStringLiteral("56.95"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    auto *matchingEntry = sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(matchingEntry->isVisible());
    QCOMPARE(matchingEntry->property("text").toString(), selected.value(QStringLiteral("title")).toString());
    QVERIFY(sameEntry());
    const auto beforeMatchingSelection = frequency();
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_COMPARE(history.rowCount(), 1);
    QTRY_VERIFY(frequency() > beforeMatchingSelection);
    QVERIFY(sameEntry());
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("matchingSearchHistoryEntry")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))
                && sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
    auto *matchingPanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(matchingPanel->property("historical").toBool());
    QCOMPARE(matchingPanel->property("detail").toString(), history.data(history.index(0),
             history.roleNames().key("placeDetail")).toString());
    waitForLayers(window);

    openSearch();
    selectHistory();
    // Each search action pushes a new SearchPage. The page used above may
    // already have been destroyed, so obtain dialogs from the current page.
    auto *activeSearchPage = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
    QVERIFY(activeSearchPage && activeSearchPage->isVisible());
    auto *historySettingsDialog = activeSearchPage->findChild<QObject *>(QStringLiteral("searchHistorySettingsDialog"));
    auto *clearHistoryDialog = activeSearchPage->findChild<QObject *>(QStringLiteral("clearSearchHistoryDialog"));
    QVERIFY(historySettingsDialog);
    QVERIFY(clearHistoryDialog);
    QVERIFY(history.record(QStringLiteral("A second place"), {}, {24.2, 56.9}));
    QCOMPARE(history.rowCount(), 2);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("searchResults"))->property("count").toInt(), 2);
    // DelegateModel can retain a removed delegate with index -1 during transitions.
    // Find a live row, rather than the first matching object in the scene tree.
    std::function<QQuickItem *(QQuickItem *)> liveRemove = [&](QQuickItem *item) -> QQuickItem * {
        if (item->objectName() == QStringLiteral("searchHistoryEntry")
            && item->property("index").toInt() >= 0 && item->isVisible())
            return sceneItem(item, QStringLiteral("removeSearchHistoryEntry"));
        for (auto *child : item->childItems())
            if (auto *found = liveRemove(child))
                return found;
        return nullptr;
    };
    QTRY_VERIFY(liveRemove(window->contentItem()));
    auto *remove = liveRemove(window->contentItem());
    QVERIFY(remove->isVisible());
    QSignalSpy removeClicked(remove, SIGNAL(clicked()));
    QVERIFY(removeClicked.isValid());
    const QPoint removeCenter = sceneCenter(remove);
    QVERIFY(QRect(QPoint(0, 0), window->size()).contains(removeCenter));
    saveScreenshot(window, QStringLiteral("phone-search-history-before-remove.png"));
    QTest::touchEvent(window, touch).press(0, removeCenter, window);
    QTest::touchEvent(window, touch).release(0, removeCenter, window);
    QTest::qWait(300);
    QTRY_COMPARE(removeClicked.size(), 1);
    QTRY_COMPARE(history.rowCount(), 1);
    SearchHistory reloaded(directory.filePath(QStringLiteral("search-history.json")));
    QCOMPARE(reloaded.rowCount(), 1);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("searchHistoryEnabled") && item("searchHistoryEnabled")->isVisible());
    // The dialog assigns this button's name onOpened, after its entry transition.
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    tap(QStringLiteral("searchHistoryEnabled"));
    QTRY_VERIFY(!history.enabled());
    tap(QStringLiteral("closeSearchHistorySettings"));
    // The underlying page is already visible while the modal exit transition
    // still consumes touches. Wait until the overlay is actually gone.
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    QTRY_VERIFY(item("searchPlaceholder") && item("searchPlaceholder")->isVisible());
    QTRY_COMPARE(item("searchResults")->property("count").toInt(), 0);
    QCOMPARE(item("searchPlaceholder")->property("text").toString(), QStringLiteral("No navigation history"));
    QVERIFY(history.record(QStringLiteral("Ignored"), {}, {0, 0}));
    QCOMPARE(history.count(), 1);
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("searchHistoryEnabled") && item("searchHistoryEnabled")->isVisible());
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    tap(QStringLiteral("searchHistoryEnabled"));
    QTRY_VERIFY(history.enabled());
    map->search()->selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(clearHistoryDialog->property("opened").toBool());
    QTRY_VERIFY(item("cancelClearSearchHistory") && item("cancelClearSearchHistory")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-clear-search-history.png"));
    tap(QStringLiteral("cancelClearSearchHistory"));
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QCOMPARE(history.count(), 1);
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(item("confirmClearSearchHistory") && item("confirmClearSearchHistory")->isVisible());
    tap(QStringLiteral("confirmClearSearchHistory"));
    QTRY_COMPARE(history.count(), 0);
    QVERIFY(map->search()->recentCategories().isEmpty());
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    QTRY_VERIFY(item("searchPlaceholder") && item("searchPlaceholder")->isVisible());
    map->search()->selectCategory(QStringLiteral("shop"));
    QCOMPARE(map->search()->recentCategories().size(), 1);
    tap(QStringLiteral("openSearchHistorySettings"));
    QTRY_VERIFY(historySettingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("closeSearchHistorySettings") && item("closeSearchHistorySettings")->isVisible());
    QTRY_VERIFY(item("clearSearchHistory") && item("clearSearchHistory")->isEnabled());
    tap(QStringLiteral("clearSearchHistory"));
    QTRY_VERIFY(item("confirmClearSearchHistory") && item("confirmClearSearchHistory")->isVisible());
    tap(QStringLiteral("confirmClearSearchHistory"));
    QTRY_VERIFY(map->search()->recentCategories().isEmpty());
    QTRY_VERIFY(!clearHistoryDialog->property("visible").toBool());
    QTRY_VERIFY(!historySettingsDialog->property("visible").toBool());
    tap(QStringLiteral("searchCategories"));
    map->search()->selectCategory(QStringLiteral("sustenance"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_VERIFY(item("searchMorePlaces") && item("searchMorePlaces")->isVisible());
    QCOMPARE(map->search()->searchRadius(), 10000);
    tap(QStringLiteral("searchMorePlaces"));
    QCOMPARE(map->search()->searchRadius(), 20000);
    QTRY_VERIFY(!map->search()->busy());
    map->search()->setQuery(QStringLiteral("cafe"));
    QCOMPARE(map->search()->searchRadius(), 10000);
    map->search()->setQuery(QStringLiteral("unlikely nonexistent place name 12345"));
    QTRY_VERIFY(!map->search()->busy());
    QTRY_VERIFY(item("searchMoreEmptyMessage") && item("searchMoreEmptyMessage")->isVisible());
    QVERIFY(item("searchMorePlaces")->isVisible());
    QVERIFY(!item("searchPlaceholder")->isVisible());

    auto *query = item("placeQuery");
    auto *searchMore = item("searchMorePlaces");
    QVERIFY(query && searchMore);
    const auto *accessibleMore = QAccessible::queryAccessibleInterface(searchMore);
    QVERIFY(accessibleMore);
    QCOMPARE(accessibleMore->text(QAccessible::Description),
             item("searchMoreEmptyMessage")->property("text").toString());
    query->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(searchMore->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(map->search()->searchRadius(), 20000);
}

template<typename Find, typename Tap>
static void selectTypedDestination(QQuickWindow *window, MapView *map,
                                   QPointF &location, const Find &item, const Tap &tap)
{
    for (const auto &name : {QStringLiteral("routeStops"), QStringLiteral("replaceRouteDestination"),
                             QStringLiteral("routePointSearch")}) {
        QVERIFY2(tap(name), qPrintable(name));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
    }
    QVERIFY(tap(QStringLiteral("placeQuery")));
    QTRY_VERIFY(item(QStringLiteral("placeQuery")) && item(QStringLiteral("placeQuery"))->hasActiveFocus());
    for (const auto character : QStringLiteral("100 BRIDGE STREET WESTBROOK"))
        QTest::keyClick(window, character.toLatin1());
    auto *search = map->search();
    QTRY_VERIFY(!search->busy());
    QTRY_VERIFY(item(QStringLiteral("searchResult"))
                && item(QStringLiteral("searchResult"))->property("placeTitle").toString() == QStringLiteral("100"));
    location = item(QStringLiteral("searchResult"))->property("placeLocation").toPointF();
    QCOMPARE(search->data(search->index(0), search->roleNames().key("navigationAddress")).toString(),
             QStringLiteral("Bridge Street 100, Westbrook"));
    QVERIFY(tap(QStringLiteral("searchResult")));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
}

static void checkImportedRouteAddress(const QTemporaryDir &directory, const QPointF &location)
{
    SearchHistory reloaded(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reloaded.count(), 4);
    QVERIFY(reloaded.recordNavigationAddress(QStringLiteral("Bridge Street 100, Westbrook"), {location.x() + 0.002, location.y()}));
    QCOMPARE(reloaded.count(), 4);
    for (const auto &value : reloaded.backupEntries()) {
        const auto entry = value.toObject();
        if (entry.value("pointDescription").toString() == QStringLiteral("address#Bridge Street 100, Westbrook"))
            QCOMPARE(entry.value("longitude").toDouble(), location.x());
    }
    SearchHistory imported(directory.filePath("imported-navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(imported.importBackup(reloaded.backupEntries()));
    SearchHistory importedRestart(directory.filePath("imported-navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(importedRestart.count(), 4);
    int restoredAddresses = 0;
    for (const auto &value : importedRestart.backupEntries()) {
        const auto entry = value.toObject();
        if (entry.value("pointDescription").toString() == QStringLiteral("address#Bridge Street 100, Westbrook")) {
            ++restoredAddresses;
            QCOMPARE(entry.value("longitude").toDouble(), location.x());
            QCOMPARE(entry.value("latitude").toDouble(), location.y());
        }
    }
    QCOMPARE(restoredAddresses, 1);
}

void SearchHistoryTest::requiresCompleteHouseIdentity()
{
    const auto firstIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    const auto otherIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Other Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    QCOMPARE(firstIdentity, QStringLiteral("Bridge Street 100, Westbrook"));
    QCOMPARE(otherIdentity, QStringLiteral("Other Street 100, Westbrook"));
    QVERIFY(MapSearch::structuredHouseIdentity({}, QStringLiteral("100"), QStringLiteral("Westbrook")).isEmpty());
    QVERIFY(MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), {}, QStringLiteral("Westbrook")).isEmpty());
    QVERIFY(MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), QStringLiteral("100"), {}).isEmpty());
}

void StartupSearchScenariosTest::recordsTypedRouteAddressWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("100_bridge_street"), directory);
    QVERIFY(file.isLocalFile());
    SearchHistory searchHistory(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    SearchMapWindow fixture;
    fixture.initialize({{QStringLiteral("searchHistory"), QVariant::fromValue(&searchHistory)},
                        {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigation)}});
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(-70.46783, 43.75258), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    auto *planner = map->routePlanner();
    NavigationHistoryRecorder recorder(planner, &navigation, [](const QPointF &, auto done) { done({}); });
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({{-70.49, 43.74}, {-70.45, 43.76}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(navigation.clear());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [window, touch, &item](const QString &name) {
        QQuickItem *control = nullptr;
        if (!QTest::qWaitFor([&] {
                control = item(name);
                return control && control->isVisible() && control->isEnabled();
            }, 5000))
            return false;
        return CheckedTouch::tapControl(window, touch, control);
    };
    QPointF location;
    selectTypedDestination(window, map, location, item, tap);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(searchHistory.count(), 0);
    QCOMPARE(navigation.count(), 0);
    QVERIFY(tap(QStringLiteral("applyRouteStops")));
    QTRY_COMPARE(navigation.count(), 1);
    const auto address = navigation.backupEntries().first().toObject();
    QCOMPARE(address.value("pointDescription").toString(), QStringLiteral("address#Bridge Street 100, Westbrook"));
    QCOMPARE(address.value("longitude").toDouble(), location.x());
    QCOMPARE(address.value("latitude").toDouble(), location.y());
    const auto firstIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Bridge Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    const auto otherIdentity = MapSearch::structuredHouseIdentity(QStringLiteral("Other Street"), QStringLiteral("100"), QStringLiteral("Westbrook"));
    planner->beginTo({location.x() + 0.001, location.y()}, {}, firstIdentity, true);
    QCOMPARE(navigation.count(), 1);
    const auto again = navigation.backupEntries().first().toObject();
    QCOMPARE(again.value("longitude").toDouble(), location.x());
    QCOMPARE(again.value("latitude").toDouble(), location.y());
    QVERIFY(again.value("intervalValues").toString() != address.value("intervalValues").toString());
    planner->beginTo({location.x() + 0.003, location.y()}, {}, otherIdentity, true);
    QVERIFY(navigation.record(QStringLiteral("Bridge Street 100, Westbrook"), {}, location));
    QVERIFY(navigation.recordPoi(QStringLiteral("Bridge Street 100, Westbrook"), {}, location, {}));
    QCOMPARE(navigation.count(), 4);
    checkImportedRouteAddress(directory, location);
}
