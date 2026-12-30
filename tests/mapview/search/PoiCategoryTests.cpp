#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "PoiFilterTest.h"
#include "SearchMapWindow.h"
#include "SearchTestSupport.h"
#include "map/MapView.h"
#include "mapview/TestSupport.h"
#include "search/category-suggestions/PoiCategorySuggestions.h"
#include "search/MapSearch.h"
#include "search/PoiConditions.h"
#include "search/PoiTypePhrase.h"
#include "search/SearchHistory.h"

#include <QAccessible>
#include <QClipboard>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLineF>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>

#include <algorithm>
#include <memory>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;
using SearchTestSupport::tapSearchItem;

namespace {
int firstPoiSuggestionRow(const MapSearch &search, const QString &expectedTitle)
{
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto titleRole = search.roleNames().key("placeTitle");
    for (int row = 0; row < search.rowCount(); ++row) {
        const auto index = search.index(row);
        if (search.data(index, suggestionRole).toBool()
            && search.data(index, titleRole).toString() == expectedTitle)
            return row;
    }
    return -1;
}
}

void StartupSearchScenariosTest::showsPoiNamesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(file.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), file};
    map->restoreMaps(maps, QPointF(2.2945, 48.8584), 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    auto *search = map->search();
    search->setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY(!search->busy());
    int tower = -1;
    for (int row = 0; row < search->rowCount(); ++row) {
        const auto names = search->osmPoi(row).value(QStringLiteral("names")).toMap();
        if (names.value(QString()).toString() == QLatin1String("Tour Eiffel")
            && names.value(QStringLiteral("en")).toString() == QLatin1String("Eiffel Tower")) {
            tower = row;
            break;
        }
    }
    QVERIFY(tower >= 0);
    auto *list = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(list);
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, tower), Q_ARG(int, 2)));
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, tower)) && result && result->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        QVERIFY(item && item->isVisible());
        revealControl(item);
        QTest::qWait(100);
        const auto bounds = item->mapRectToScene(item->boundingRect());
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds));
        for (auto *parent = item->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip())
                QVERIFY(parent->mapRectToScene(parent->boundingRect()).contains(bounds));
        }
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(result);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTRY_VERIFY(item("poiNames") && item("poiNames")->isVisible());
    waitForLayers(window);
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-poi-names-before-tap.png"));
    tap(item("poiNames"));
    QTRY_VERIFY(item("poiNames")->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-poi-names-after-tap.png"));
    QTRY_VERIFY(item("poiName-en") && item("poiName-en")->isVisible());
    QCOMPARE(item("poiName-en")->property("text").toString(), QStringLiteral("en: Eiffel Tower"));
    revealControl(item("poiName-en"));
    saveScreenshot(window, QStringLiteral("phone-poi-names.png"));
    QGuiApplication::clipboard()->clear();
    auto point = sceneCenter(item("poiName-en"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("en: Eiffel Tower"));
    QTest::touchEvent(window, touch).release(0, point, window);
    QVERIFY(item("poiNames")->property("checked").toBool());
    auto *copyName = item("copyPoiName-en");
    QTRY_VERIFY(copyName && copyName->isVisible());
    revealControl(copyName);
    QGuiApplication::clipboard()->clear();
    copyName->forceActiveFocus();
    QTRY_VERIFY(copyName->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("en: Eiffel Tower"));
    const auto *namesAccessible = QAccessible::queryAccessibleInterface(item("poiNames"));
    QVERIFY(namesAccessible);
    QCOMPARE(namesAccessible->role(), QAccessible::Button);
    QVERIFY(namesAccessible->text(QAccessible::Name).startsWith(QStringLiteral("Names")));
    item("poiNames")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!item("poiNames")->property("checked").toBool());
    QTRY_VERIFY(item("poiAlternateNames") && item("poiAlternateNames")->isVisible());
    tap(item("poiAlternateNames"));
    QTRY_VERIFY(item("poiAlternateName-sr") && item("poiAlternateName-sr")->isVisible());
    QCOMPARE(item("poiAlternateName-sr")->property("text").toString(), QString::fromUtf8("sr: Ајфелов торањ"));
    revealControl(item("poiAlternateName-sr"));
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-poi-alternate-names.png"));
    QGuiApplication::clipboard()->clear();
    point = sceneCenter(item("poiAlternateName-sr"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString::fromUtf8("sr: Ајфелов торањ"));
    QTest::touchEvent(window, touch).release(0, point, window);
    QVERIFY(item("poiAlternateNames")->property("checked").toBool());
    auto *copyAlternate = item("copyPoiAlternateName-sr");
    QTRY_VERIFY(copyAlternate && copyAlternate->isVisible());
    revealControl(copyAlternate);
    QGuiApplication::clipboard()->clear();
    copyAlternate->forceActiveFocus();
    QTRY_VERIFY(copyAlternate->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString::fromUtf8("sr: Ајфелов торањ"));
    const auto *alternateAccessible = QAccessible::queryAccessibleInterface(item("poiAlternateNames"));
    QVERIFY(alternateAccessible);
    QCOMPARE(alternateAccessible->role(), QAccessible::Button);
    QVERIFY(alternateAccessible->text(QAccessible::Name).startsWith(QStringLiteral("Alternate names")));
    item("poiAlternateNames")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!item("poiAlternateNames")->property("checked").toBool());
}

static bool hasBeerGarden(MapSearch *search)
{
    const auto titleRole = search->roleNames().key("placeTitle");
    for (int row = 0; row < search->rowCount(); ++row) {
        if (search->data(search->index(row), titleRole).toString().contains(QStringLiteral("Biergarten")))
            return true;
    }
    return false;
}

static void findOpeningHours(MapSearch *search, int &hoursRow, QString &schedule)
{
    for (int row = 0; row < search->rowCount(); ++row) {
        schedule = search->osmPoi(row).value(QStringLiteral("openingHours")).toString();
        if (!schedule.isEmpty()) {
            hoursRow = row;
            break;
        }
    }
    QVERIFY2(hoursRow >= 0, "The Biergarten results should include a POI with opening hours");
    QCOMPARE(search->historyPoiMetadata(hoursRow).value(QStringLiteral("openingHours")).toString(), schedule);
}

static void openScheduledResult(QQuickWindow *window, QPointingDevice *touch, int hoursRow)
{
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, hoursRow), Q_ARG(int, 2)));
    QQuickItem *result = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                          Q_ARG(int, hoursRow)) && result && result->isVisible());
    const auto position = sceneCenter(result);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
}

void StartupSearchScenariosTest::searchesPoiCategoriesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    const QPointF center(13.73815, 51.04933);
    SearchMapWindow fixture;
    fixture.open(poiMap, center);
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
    auto *search = map->search();
    QVERIFY(search->categories().size() > 5);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) { tapSearchItem(window, touch, name); };
    tap(QStringLiteral("searchCategories"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategory-sustenance")));
    saveScreenshot(window, QStringLiteral("phone-search-categories.png"));
    tap(QStringLiteral("searchCategory-sustenance"));
    QTRY_COMPARE(search->category(), QStringLiteral("sustenance"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(search->rowCount() > 0);
    QVERIFY(hasBeerGarden(search));
    search->setCategory(QStringLiteral("shop"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(!hasBeerGarden(search));
    search->setCategory(QStringLiteral("sustenance"));
    search->setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search->busy());
    QVERIFY(hasBeerGarden(search));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchResult")));
    saveScreenshot(window, QStringLiteral("phone-search-category-results.png"));
    int hoursRow = -1;
    QString schedule;
    findOpeningHours(search, hoursRow, schedule);
    if (QTest::currentTestFailed())
        return;
    const QTemporaryDir historyDir;
    QVERIFY(historyDir.isValid());
    SearchHistory hoursHistory(historyDir.filePath(QStringLiteral("history.json")));
    QVERIFY(hoursHistory.recordPoi(QStringLiteral("Hours POI"), {}, QPointF(13.0, 51.0),
                                   search->historyPoiMetadata(hoursRow)));
    SearchHistory reloadedHours(historyDir.filePath(QStringLiteral("history.json")));
    QCOMPARE(reloadedHours.backupEntries().first().toObject().value(QStringLiteral("openingHours")).toString(), schedule);
    QVERIFY(reloadedHours.recordPoi(QStringLiteral("Hours POI"), {}, QPointF(13.0, 51.0), {}));
    QCOMPARE(reloadedHours.backupEntries().first().toObject().value(QStringLiteral("openingHours")).toString(), schedule);
    openScheduledResult(window, touch, hoursRow);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item(QStringLiteral("placePanel")) && item(QStringLiteral("placePanel"))->isVisible());
    const auto hours = [&] { return item(QStringLiteral("poiOpeningHours")); };
    QTRY_VERIFY(hours() && hours()->isVisible());
    waitForLayers(window);
    QTest::qWait(500);
    const auto hoursText = hours()->property("text").toString();
    QVERIFY(hoursText.endsWith(schedule));
    QVERIFY(hoursText.startsWith(QStringLiteral("Open now\n"))
            || hoursText.startsWith(QStringLiteral("Closed now\n")));
    saveScreenshot(window, QStringLiteral("phone-search-poi-opening-hours.png"));
    revealControl(hours());
    QGuiApplication::clipboard()->clear();
    const auto hoursPosition = sceneCenter(hours());
    QTest::touchEvent(window, touch).press(0, hoursPosition, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), hoursText);
    QTest::touchEvent(window, touch).release(0, hoursPosition, window);
    auto *copyHours = item(QStringLiteral("copyPoiOpeningHours"));
    QVERIFY(copyHours && copyHours->isVisible());
    const auto *copyAccessible = QAccessible::queryAccessibleInterface(copyHours);
    QVERIFY(copyAccessible);
    QCOMPARE(copyAccessible->role(), QAccessible::Button);
    QCOMPARE(copyAccessible->text(QAccessible::Name), QStringLiteral("Copy opening hours"));
    QGuiApplication::clipboard()->clear();
    copyHours->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), hoursText);

    auto *panel = item(QStringLiteral("placePanel"));
    QVERIFY(panel->setProperty("osmPoi", QVariantMap{{QStringLiteral("openingHours"), QStringLiteral("unknown")}}));
    QTRY_COMPARE(hours()->property("text").toString(), QStringLiteral("Opening hours: unknown"));
    revealControl(hours());
    QGuiApplication::clipboard()->clear();
    const auto unknownPosition = sceneCenter(hours());
    QTest::touchEvent(window, touch).press(0, unknownPosition, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Opening hours: unknown"));
    QTest::touchEvent(window, touch).release(0, unknownPosition, window);
    QVERIFY(panel->setProperty("osmPoi", QVariantMap{}));
    QTRY_VERIFY(!hours()->isVisible());
    QVERIFY(!copyHours->isVisible());
}

void StartupSearchScenariosTest::reopensRealPoiHistoryWithLocale()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(eiffel.toLocalFile()));
    MapSearch search;
    search.setCenter(QPointF(2.2945, 48.8584));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 10000);
    int tower = -1;
    for (int row = 0; row < search.rowCount(); ++row) {
        if (search.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QStringLiteral("Tour Eiffel")) {
            tower = row;
            break;
        }
    }
    QVERIFY(tower >= 0);
    const auto metadata = search.historyPoiMetadata(tower);
    QCOMPARE(metadata.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("tourism"));
    QVERIFY(!metadata.value(QStringLiteral("poiSubtypeKey")).toString().isEmpty());
    const auto roles = search.roleNames();
    const auto title = search.data(search.index(tower), roles.key("placeTitle")).toString();
    const auto location = search.data(search.index(tower), roles.key("placeLocation")).toPointF();
    const auto path = directory.filePath(QStringLiteral("history.json"));
    {
        SearchHistory history(path);
        QVERIFY(history.recordPoi(title, {}, location, metadata));
    }
    SearchHistory reopened(path);
    const auto rows = reopened.filteredHistory(nullptr, title);
    QCOMPARE(rows.size(), 1);
    const auto row = rows.first().toMap();
    const auto key = search.historyPoiCategory(
        row.value(QStringLiteral("historyPoiCategoryKey")).toString(),
        row.value(QStringLiteral("historyPoiSubtypeKey")).toString());
    QCOMPARE(key, QStringLiteral("tourism"));
    QCOMPARE(search.historyPoiCategoryTitle(key), QStringLiteral("Tourism"));
    for (const auto &translation : {qMakePair(QStringLiteral("de"), QStringLiteral("Tourismus")),
                                    qMakePair(QStringLiteral("fr"), QStringLiteral("Tourisme"))}) {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral("osmlin_") + translation.first,
                                QCoreApplication::applicationDirPath()));
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto remove = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        QCOMPARE(search.historyPoiCategoryTitle(key), translation.second);
    }
    QCOMPARE(search.historyPoiCategoryTitle(key), QStringLiteral("Tourism"));
}

static void verifyLegacyRecentFilters(QSettings &settings, const QString &custom)
{
    settings.setValue(QStringLiteral("search/recentPoiFilters"), QStringList{QStringLiteral("bakery"), custom});
    MapSearch legacy;
    legacy.setSettings(settings);
    const auto legacyRecent = legacy.recentCategories();
    QCOMPARE(legacyRecent.size(), 2);
    QCOMPARE(legacyRecent.at(0).toMap().value(QStringLiteral("key")).toString(), QStringLiteral("poi-type:shop/bakery"));
    QCOMPARE(legacyRecent.at(1).toMap().value(QStringLiteral("key")).toString(), custom);
}

void PoiFilterTest::decodesLegacyRecentFilters()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    const auto custom = search.saveCustomFilter({}, QStringLiteral("Defined other postcode"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}});
    QCOMPARE(custom, QStringLiteral("user_defined_other_postcode"));
    verifyLegacyRecentFilters(settings, custom);
}

void StartupSearchScenariosTest::searchesLocalizedPoiCategoriesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::German));
    QCOMPARE(poiTypePhrase(QStringLiteral("parking")), QStringLiteral("Parkplatz"));

    SearchMapWindow fixture;
    fixture.open(poiMap, QPointF(13.73815, 51.04933));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    auto *search = map->search();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("searchAction")), "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);

    const auto suggestionRole = search->roleNames().key("categorySuggestion");
    const auto titleRole = search->roleNames().key("placeTitle");
    const auto parkingSuggestion = [&] {
        int result = -1;
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == u"Parking") {
                if (result != -1)
                    return -1;
                result = row;
            }
        }
        return result;
    };
    search->setQuery(QStringLiteral("Parkplatz"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    search->setQuery(QStringLiteral("Parkhaus"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
    QVERIFY(results);
    const int row = parkingSuggestion();
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, row), Q_ARG(int, 2)));
    QQuickItem *suggestion = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, suggestion),
                                          Q_ARG(int, row)) && suggestion && suggestion->isVisible());
    saveScreenshot(window, QStringLiteral("phone-search-localized-poi-category.png"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(suggestion);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(search->category(), QStringLiteral("parking"));
    QCOMPARE(search->query(), QString());
    search->setCategory({});

    QLocale::setDefault(QLocale(QLocale::French));
    search->setQuery(QStringLiteral("stationnement"));
    QTRY_VERIFY(parkingSuggestion() >= 0);
    search->setQuery(QStringLiteral("parking"));
    QTRY_VERIFY(parkingSuggestion() >= 0);

    QLocale::setDefault(QLocale(QLocale::German));
    const auto typeQuery = search->poiQuery(QStringLiteral("poi-type:shop/bakery"));
    QVERIFY(typeQuery);
    QCOMPARE(typeQuery->categories.value(QStringLiteral("shop")), QStringList{QStringLiteral("bakery")});
    for (const auto &category : search->categories())
        QVERIFY(category.toMap().value(QStringLiteral("key")).toString() != QStringLiteral("bakery"));
    const auto bakerySuggestion = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == QStringLiteral("Bäckerei"))
                return row;
        }
        return -1;
    };
    search->setQuery(QStringLiteral("Backstube"));
    QTRY_VERIFY(bakerySuggestion() >= 0);
    const int bakeryRow = bakerySuggestion();
    QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, bakeryRow), Q_ARG(int, 2)));
    suggestion = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, suggestion),
                                          Q_ARG(int, bakeryRow)) && suggestion && suggestion->isVisible());
    const auto bakeryPosition = sceneCenter(suggestion);
    QTest::touchEvent(window, touch).press(0, bakeryPosition, window);
    QTest::touchEvent(window, touch).release(0, bakeryPosition, window);
    QTRY_COMPARE(search->category(), QStringLiteral("poi-type:shop/bakery"));
    auto *clearCategory = sceneItem(window->contentItem(), QStringLiteral("clearPoiCategory"));
    QVERIFY(clearCategory);
    QTRY_VERIFY(clearCategory->property("text").toString().contains(QStringLiteral("Bäckerei")));
    const auto recent = search->recentCategories();
    QVERIFY(std::any_of(recent.cbegin(), recent.cend(),
                         [](const auto &entry) { return entry.toMap().value(QStringLiteral("key")) == QStringLiteral("poi-type:shop/bakery"); }));
    saveScreenshot(window, QStringLiteral("phone-search-localized-bakery.png"));
    search->setCategory(QStringLiteral("poi-type:sustenance/biergarten"));
    search->setQuery({});
    QTRY_VERIFY_WITH_TIMEOUT(!search->busy(), 10000);
    const auto hasBeerGarden = [&] {
        for (int row = 0; row < search->rowCount(); ++row) {
            if (search->data(search->index(row), titleRole).toString().contains(QStringLiteral("Biergarten")))
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasBeerGarden(), 10000);
    search->setCategory({});
    search->setQuery(QStringLiteral("supermarket"));
    const auto countSuggestions = [&](const QString &title) {
        int count = 0;
        for (int row = 0; row < search->rowCount(); ++row) {
            const auto index = search->index(row);
            if (search->data(index, suggestionRole).toBool()
                && search->data(index, titleRole).toString() == title)
                ++count;
        }
        return count;
    };
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("supermarket"))), 1);
    search->setQuery(QStringLiteral("mall"));
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("mall"))), 1);
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    search->setSettings(settings);
    const auto custom = search->saveCustomFilter({}, QStringLiteral("Defined other postcode"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}});
    QCOMPARE(custom, QStringLiteral("user_defined_other_postcode"));
    const auto customQuery = search->poiQuery(custom);
    QVERIFY(customQuery);
    QVERIFY(customQuery->categories.contains(QStringLiteral("shop")));
    const QString registryId = QStringLiteral("poi-type:user_defined_other/user_defined_other_postcode");
    const auto registryQuery = search->poiQuery(registryId);
    QVERIFY(registryQuery);
    QCOMPARE(registryQuery->categories.value(QStringLiteral("user_defined_other")),
             QStringList{QStringLiteral("user_defined_other_postcode")});
    search->setQuery(QStringLiteral("user_defined_other_postcode"));
    QTRY_COMPARE(countSuggestions(poiTypePhrase(QStringLiteral("user_defined_other_postcode"))), 1);
    search->selectCategory(registryId);
    QCOMPARE(search->category(), registryId);
    MapSearch reloaded;
    reloaded.setSettings(settings);
    const auto saved = reloaded.recentCategories();
    QVERIFY(std::any_of(saved.cbegin(), saved.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")).toString() == registryId;
    }));
    verifyLegacyRecentFilters(settings, custom);
}

void StartupSearchScenariosTest::searchesLocalizedPoiFilters()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::German));
    QCOMPARE(poiTypePhrase(QStringLiteral("parking")), QStringLiteral("Parkplatz"));
    MapSearch search;
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto titleRole = search.roleNames().key("placeTitle");
    const auto suggestionCount = [&](const QString &expectedTitle) {
        int count = 0;
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, suggestionRole).toBool()
                && search.data(index, titleRole).toString() == expectedTitle)
                ++count;
        }
        return count;
    };
    search.setQuery(QStringLiteral("Parkhaus"));
    QTRY_COMPARE(suggestionCount(QStringLiteral("Parking")), 1);
    // Restaurant is found by a German synonym while retaining its display title.
    search.setQuery(QStringLiteral("Gasthaus"));
    QTRY_COMPARE(suggestionCount(QStringLiteral("Restaurant")), 1);
    QLocale::setDefault(QLocale(QLocale::English));
    QCOMPARE(poiTypePhrase(QStringLiteral("description")), QStringLiteral("Description"));
    // The existing Restaurant suggestion makes the following model reset observable.
    QSignalSpy refreshed(&search, &QAbstractItemModel::modelReset);
    search.setQuery(QStringLiteral("description"));
    QTRY_COMPARE(refreshed.count(), 1);
    for (int row = 0; row < search.rowCount(); ++row) {
        const auto index = search.index(row);
        QVERIFY(!search.data(index, suggestionRole).toBool()
                || search.data(index, titleRole).toString() != QLatin1String("Description"));
    }
    QLocale::setDefault(QLocale(QLocale::German));
    search.selectCategory(QStringLiteral("parking"));
    QCOMPARE(search.category(), QStringLiteral("parking"));
    search.setCategory({});
    QLocale::setDefault(QLocale(QLocale::French));
    search.setQuery(QStringLiteral("stationnement"));
    QTRY_COMPARE(suggestionCount(QStringLiteral("Parking")), 1);
    search.setQuery(QStringLiteral("parking"));
    QTRY_COMPARE(suggestionCount(QStringLiteral("Parking")), 1);
    QLocale::setDefault(QLocale(QLocale::German));
    search.setQuery(QStringLiteral("definitely-not-a-poi-filter"));
    QTRY_COMPARE(suggestionCount(QStringLiteral("Parking")), 0);

    QLocale::setDefault(QLocale(QLocale::English));
    const auto categoriesBefore = search.categories();
    search.setQuery(QStringLiteral("Tourist attraction"));
    QStringList attractions;
    for (const auto &result : search.localResults()) {
        if (result.title == QStringLiteral("Tourist attraction"))
            attractions.append(result.categorySuggestion);
    }
    QCOMPARE(attractions, QStringList{QStringLiteral("poi-type:tourism/attraction")});
    const auto water = search.poiQuery(QStringLiteral("poi-filter:man_made/water_filter"));
    QVERIFY(water.has_value());
    QCOMPARE(water->categories.size(), 3);
    QCOMPARE(water->categories.value(QStringLiteral("natural")), QStringList{QStringLiteral("spring")});
    QCOMPARE(water->categories.value(QStringLiteral("service")), QStringList{QStringLiteral("water_tap")});
    const auto taps = water->categories.value(QStringLiteral("man_made"));
    QCOMPARE(QSet<QString>(taps.cbegin(), taps.cend()),
             (QSet<QString>{QStringLiteral("water_well"), QStringLiteral("drinking_water"),
                            QStringLiteral("watering_place")}));
    search.setQuery(QStringLiteral("Air transport"));
    QTRY_VERIFY(firstPoiSuggestionRow(search, QStringLiteral("Air transport")) >= 0);
    search.enterCategorySuggestion(firstPoiSuggestionRow(search, QStringLiteral("Air transport")));
    const auto id = QStringLiteral("poi-filter:transportation/air_transport");
    QCOMPARE(search.category(), id);
    QCOMPARE(search.categoryTitle(id), QStringLiteral("Air transport"));
    const auto selected = search.poiQuery(id);
    QVERIFY(selected.has_value());
    QCOMPARE(selected->categories.size(), 1);
    const auto types = selected->categories.value(QStringLiteral("transportation"));
    QCOMPARE(QSet<QString>(types.cbegin(), types.cend()),
             (QSet<QString>{QStringLiteral("aerodrome"), QStringLiteral("helipad"),
                            QStringLiteral("runway"), QStringLiteral("aeroway_terminal"),
                            QStringLiteral("aeroway_gate"), QStringLiteral("spaceport")}));
    QCOMPARE(search.categories(), categoriesBefore);
    const auto filterRecent = search.recentCategories();
    QVERIFY(std::any_of(filterRecent.cbegin(), filterRecent.cend(),
                        [&](const auto &entry) { return entry.toMap().value(QStringLiteral("key")) == id; }));
    search.setCategory({});
    search.setQuery({});
    QTRY_VERIFY(search.localResults().isEmpty());
}

void PoiFilterTest::matchesTranslatedKeysByKind()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::English));
    // Model independent translated names for the same raw Android key.
    const QVector<PoiCategorySuggestions::Candidate> collision{
        {QStringLiteral("shared"), QStringLiteral("poi-category:shared"), QStringLiteral("Catégorie traduite"),
         {QStringLiteral("Catégorie traduite"), QStringLiteral("station commune")}},
        {QStringLiteral("shared"), QStringLiteral("poi-filter:test/shared"), QStringLiteral("Gare filtrée"),
         {QStringLiteral("Gare filtrée"), QStringLiteral("station commune")}},
        {QStringLiteral("shared"), QStringLiteral("poi-type:test/shared"), QStringLiteral("Terminal traduit"),
         {QStringLiteral("Terminal traduit"), QStringLiteral("station commune")}}
    };
    const auto collisionIds = [&](const QString &query) {
        QStringList ids;
        for (const auto &result : PoiCategorySuggestions::matching(collision, query))
            ids.append(result.id);
        return ids;
    };
    QCOMPARE(collisionIds(QStringLiteral("Catégorie")), QStringList{QStringLiteral("poi-category:shared")});
    QCOMPARE(collisionIds(QStringLiteral("Gare")), QStringList{QStringLiteral("poi-filter:test/shared")});
    QCOMPARE(collisionIds(QStringLiteral("station")), QStringList{QStringLiteral("poi-type:test/shared")});
    QCOMPARE(collisionIds(QStringLiteral("Terminal")), QStringList{QStringLiteral("poi-type:test/shared")});
    QVERIFY(collisionIds(QStringLiteral("absent")).isEmpty());
}

void PoiFilterTest::checkPackagedCategories(MapSearch &search)
{
    search.setQuery(QStringLiteral("education"));
    const auto education = search.localResults();
    const auto educationId = QStringLiteral("poi-category:education");
    QCOMPARE(std::count_if(education.cbegin(), education.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == educationId;
    }), 1);
    const auto educationQuery = search.poiQuery(educationId);
    QVERIFY(educationQuery);
    QVERIFY(educationQuery->categories.contains(QStringLiteral("education")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:other")));
    // Android creates a synthetic map category named "Other"; it is not
    // the packaged user_defined_other category.
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:Other")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:fee")));
    QVERIFY(!search.poiQuery(QStringLiteral("poi-category:shop")));
    const auto otherId = QStringLiteral("poi-category:user_defined_other");
    search.setQuery(QStringLiteral("user_defined_other"));
    const auto otherRows = search.localResults();
    QCOMPARE(std::count_if(otherRows.cbegin(), otherRows.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == otherId;
    }), 1);
    QTRY_VERIFY(firstPoiSuggestionRow(search, poiTypePhrase(QStringLiteral("user_defined_other"))) >= 0);
    search.enterCategorySuggestion(firstPoiSuggestionRow(search, poiTypePhrase(QStringLiteral("user_defined_other"))));
    QCOMPARE(search.category(), otherId);
    const auto otherQuery = search.poiQuery(otherId);
    QVERIFY(otherQuery);
    QCOMPARE(otherQuery->categories.size(), 1);
    QVERIFY(otherQuery->categories.contains(QStringLiteral("user_defined_other")));
    QVERIFY(otherQuery->categories.value(QStringLiteral("user_defined_other")).isEmpty());
}

void PoiFilterTest::persistsLocalizedCategoryAlongsideCustomFilter()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::French));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("categories.ini")), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    const auto available = search.categories();
    search.setQuery(QStringLiteral("Transport"));
    QTRY_VERIFY(firstPoiSuggestionRow(search, QStringLiteral("Transport")) >= 0);
    search.enterCategorySuggestion(firstPoiSuggestionRow(search, QStringLiteral("Transport")));
    const auto categoryId = QStringLiteral("poi-category:transportation");
    QCOMPARE(search.category(), categoryId);
    QCOMPARE(search.categoryTitle(categoryId), QStringLiteral("Transport"));
    const auto categoryQuery = search.poiQuery(categoryId);
    QVERIFY(categoryQuery.has_value());
    QCOMPARE(categoryQuery->categories.size(), 1);
    QVERIFY(categoryQuery->categories.contains(QStringLiteral("transportation")));
    QVERIFY(categoryQuery->categories.value(QStringLiteral("transportation")).isEmpty());
    QCOMPARE(search.categories(), available);
    const auto recent = search.recentCategories();
    QVERIFY(std::any_of(recent.cbegin(), recent.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")) == categoryId;
    }));
    settings.sync();
    MapSearch reloaded;
    reloaded.setSettings(settings);
    const auto persisted = reloaded.recentCategories();
    QVERIFY(std::any_of(persisted.cbegin(), persisted.cend(), [&](const auto &entry) {
        return entry.toMap().value(QStringLiteral("key")) == categoryId;
    }));
    search.setCategory({});
    search.setQuery({});
    QVERIFY(search.localResults().isEmpty());
    QLocale::setDefault(QLocale(QLocale::English));
    search.setQuery(QStringLiteral("Transportation"));
    const auto english = search.localResults();
    QVERIFY(std::any_of(english.cbegin(), english.cend(), [&](const auto &entry) {
        return entry.categorySuggestion == categoryId && entry.title == u"Transportation";
    }));
    const auto duplicate = search.saveCustomFilter({}, QStringLiteral("Transportation"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}});
    QVERIFY(!duplicate.isEmpty());
    const auto collisions = search.localResults();
    const auto countId = [&](const auto &entries, const QString &id) {
        return std::count_if(entries.cbegin(), entries.cend(), [&](const auto &entry) {
            return entry.title == u"Transportation" && entry.categorySuggestion == id;
        });
    };
    QCOMPARE(countId(collisions, categoryId), 1);
    QCOMPARE(countId(collisions, duplicate), 1);
    const auto customQuery = search.poiQuery(duplicate);
    QVERIFY(customQuery);
    QCOMPARE(customQuery->categories.size(), 1);
    QVERIFY(customQuery->categories.contains(QStringLiteral("shop")));
    QVERIFY(customQuery->categories.value(QStringLiteral("shop")).isEmpty());
    QVERIFY(!customQuery->categories.contains(QStringLiteral("transportation")));
    checkPackagedCategories(search);
    if (QTest::currentTestFailed())
        return;

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(QStringLiteral(OSMLIN_TEST_MAP)));
    search.setCenter(QPointF(24.105, 56.95));
    search.setCollection(collection);
    search.setQuery({});
    search.selectCategory(categoryId);
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 10000);
    const auto hasTransport = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            if (search.historyPoiMetadata(row).value(QStringLiteral("poiCategoryKey")).toString()
                == QStringLiteral("transportation"))
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasTransport(), 10000);
}
