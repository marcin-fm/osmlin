#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchTestSupport.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/poi/NativeSymbolMatcher.h"
#include "search/MapSearch.h"
#include "map/MapSession.h"
#include "search/poi-interpretation/PoiInterpretation.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QLineF>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>
#include <QScopeGuard>
#include <mutex>

using namespace MapViewTestSupport;

namespace {
template<typename Tap>
void checkPoiCategories(QQuickWindow *window, MapView *map, QSettings &settings, const Tap &tap)
{
    auto *dialog = window->findChild<QObject *>(QStringLiteral("poiCategoriesDialog"));
    QVERIFY(dialog);
    auto *categoryList = qobject_cast<QQuickItem *>(dialog->property("contentItem").value<QObject *>());
    QVERIFY(categoryList);
    QVERIFY(categoryList->property("model").toList().isEmpty());
    auto *category = sceneItem(window->contentItem(), QStringLiteral("poiCategory-sustenance"));
    QVERIFY(category && category->isVisible());
    tap(sceneCenter(category));
    QTRY_COMPARE(map->poiCategories(), QStringList{QStringLiteral("sustenance")});
    QCOMPARE(settings.value(QStringLiteral("map/poiCategories")).toStringList(), map->poiCategories());
    auto *configList = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(configList);
    const auto entries = configList->property("model").toList();
    int categoryIndex = 0;
    while (categoryIndex < entries.size()
           && !entries.at(categoryIndex).toMap().value(QStringLiteral("poiCategories")).toBool())
        ++categoryIndex;
    QVERIFY(categoryIndex < entries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex",
        Q_ARG(int, categoryIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *more = sceneItem(window->contentItem(), QStringLiteral("openPoiCategories"));
    QTRY_VERIFY(more && more->isVisible());
    tap(sceneCenter(more));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    const auto available = categoryList->property("model").toList();
    QVERIFY(!available.isEmpty());
    const auto key = available.first().toMap().value(QStringLiteral("key")).toString();
    QVERIFY(!key.isEmpty());
    const auto choiceName = QStringLiteral("poiCategoryChoice-") + key;
    auto *choice = sceneItem(window->contentItem(), choiceName);
    QTRY_VERIFY(choice && choice->isVisible());
    const bool wasSelected = map->poiCategories().contains(key);
    tap(sceneCenter(choice));
    QTRY_COMPARE(map->poiCategories().contains(key), !wasSelected);
    QCOMPARE(settings.value(QStringLiteral("map/poiCategories")).toStringList(), map->poiCategories());
    tap(sceneCenter(choice));
    QTRY_COMPARE(map->poiCategories().contains(key), wasSelected);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(categoryList->property("model").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(!categoryList->property("model").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    map->setPoiCategories({});
}

template<typename Tap>
void selectBeerGardenFilter(QQuickWindow *window, MapView *map, QSettings &settings,
                            const Tap &tap, const QString &filterId)
{
    auto *configList = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(configList);
    const auto entries = configList->property("model").toList();
    int filterIndex = 0;
    while (filterIndex < entries.size()
           && !entries.at(filterIndex).toMap().value(QStringLiteral("poiFilters")).toBool())
        ++filterIndex;
    QVERIFY(filterIndex < entries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex",
        Q_ARG(int, filterIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *filtersButton = sceneItem(window->contentItem(), QStringLiteral("openPoiFilters"));
    QTRY_VERIFY(filtersButton && filtersButton->isVisible());
    tap(sceneCenter(filtersButton));
    auto *filtersDialog = window->findChild<QObject *>(QStringLiteral("poiFiltersDialog"));
    QTRY_VERIFY(filtersDialog && filtersDialog->property("opened").toBool());
    auto *filtersList = sceneItem(window->contentItem(), QStringLiteral("poiFiltersList"));
    QVERIFY(filtersList);
    const auto filters = filtersList->property("model").toList();
    int selectedIndex = 0;
    while (selectedIndex < filters.size()
           && filters.at(selectedIndex).toMap().value(QStringLiteral("key")).toString() != filterId)
        ++selectedIndex;
    QVERIFY(selectedIndex < filters.size());
    QVERIFY(QMetaObject::invokeMethod(filtersList, "positionViewAtIndex",
        Q_ARG(int, selectedIndex), Q_ARG(int, 2)));
    window->grabWindow();
    auto *filterChoice = sceneItem(window->contentItem(), QStringLiteral("poiFilter-") + filterId);
    QTRY_VERIFY(filterChoice && filterChoice->isVisible());
    tap(sceneCenter(filterChoice));
    QTRY_COMPARE(map->poiFilters(), QStringList{filterId});
    QCOMPARE(settings.value(QStringLiteral("map/appearance/default/poiFilters")).toStringList(), map->poiFilters());
    QVERIFY(QMetaObject::invokeMethod(filtersDialog, "close"));
    QTRY_VERIFY(!filtersDialog->property("visible").toBool());
}
}

void StartupSearchScenariosTest::selectsMapPoiWithTouch()
{
    QTest::failOnWarning(QRegularExpression(
        QStringLiteral("WikipediaLanguagesDialog\\.qml:\\d+: TypeError: Cannot read property '(?:width|height)' of null")));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showMaximized();
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, QPointF(13.73815, 51.04933), 17);
    QTRY_COMPARE(map->openedMaps(), maps);
    map->search()->setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!map->search()->busy());
    const auto locationRole = map->search()->roleNames().key("placeLocation");
    const auto suggestionRole = map->search()->roleNames().key("categorySuggestion");
    const auto placeRow = [&] {
        for (int row = 0; row < map->search()->rowCount(); ++row) {
            const auto index = map->search()->index(row);
            if (!map->search()->data(index, suggestionRole).toBool()
                && !map->search()->data(index, locationRole).toPointF().isNull())
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(placeRow() >= 0);
    const auto location = map->search()->data(map->search()->index(placeRow()), locationRole).toPointF();
    map->showPlace(location);
    map->clearSelectedPlace();
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);

    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    MapSession session(*map, settings);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    checkPoiCategories(window, map, settings, tap);
    if (QTest::currentTestFailed())
        return;
    const auto filterId = map->search()->saveCustomFilter({}, QStringLiteral("Beer garden overlay"), {},
        {{QStringLiteral("sustenance"), QStringList{QStringLiteral("biergarten")}}});
    QVERIFY(!filterId.isEmpty());
    selectBeerGardenFilter(window, map, settings, tap, filterId);
    if (QTest::currentTestFailed())
        return;
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(layersReady(window));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    const auto query = map->search()->poiQuery(filterId);
    QVERIFY(query.has_value());
    const auto tapPoint = sceneCenter(map);
    const auto localPoint = map->mapFromScene(tapPoint);
    const auto mapSize = map->size();
    const auto zoom = map->zoom();
    const auto azimuth = map->azimuth();
    struct Observation {
        std::mutex mutex;
        unsigned frame = 0;
        unsigned swapped = 0;
        bool matched = false;
    };
    const auto observation = std::make_shared<Observation>();
    map->m_renderObserver = [observation, localPoint, location, zoom, azimuth, query = *query]
                           (OsmAnd::IMapRenderer *renderer, qreal scale) {
        bool matched = false;
        if (renderer && renderer->getZoom() == zoom && renderer->getAzimuth() == azimuth) {
            const auto target = OsmAnd::Utilities::convert31ToLatLon(renderer->getFutureState().target31);
            if (QLineF(QPointF(target.longitude, target.latitude), location).length() < 0.00001) {
                const OsmAnd::PointI point(qRound(localPoint.x() * scale), qRound(localPoint.y() * scale));
                const auto winner = NativeSymbolMatcher::nearest(*renderer, point, scale, true, {}, {query});
                if (winner.amenity) {
                    const auto position = OsmAnd::Utilities::convert31ToLatLon(winner.amenity->position31);
                    matched = QLineF(QPointF(position.longitude, position.latitude), location).length() < 0.00001
                        && winner.amenity->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false)
                               .contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive);
                }
            }
        }
        const std::lock_guard lock(observation->mutex);
        observation->matched = matched;
        ++observation->frame;
    };
    const auto swapConnection = QObject::connect(window, &QQuickWindow::frameSwapped, window, [observation] {
        const std::lock_guard lock(observation->mutex);
        observation->swapped = observation->frame;
    }, Qt::DirectConnection);
    const auto cleanup = qScopeGuard([map, swapConnection] {
        map->m_renderObserver = {};
        QObject::disconnect(swapConnection);
    });
    const auto ready = [&] {
        bool observed;
        {
            const std::lock_guard lock(observation->mutex);
            observed = observation->frame && observation->swapped == observation->frame && observation->matched;
        }
        const bool current = observed && map->size() == mapSize && sceneCenter(map) == tapPoint
            && map->poiFilters() == QStringList{filterId} && map->poiCategories().isEmpty()
            && map->zoom() == zoom && map->azimuth() == azimuth
            && QLineF(map->center(), location).length() < 0.00001
            && layers->property("depth").toInt() == 1;
        if (!current)
            map->update();
        return current;
    };
    QTRY_VERIFY_WITH_TIMEOUT(ready(), 5000);
    QSignalSpy poiSelected(map, &MapView::poiSelected);
    QSignalSpy pointSelected(map, &MapView::mapPointSelected);
    QSignalSpy rulerChanged(map, &MapView::rulerChanged);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(dialog);
    tap(tapPoint);
    QTRY_VERIFY(map->property("pendingTapValid").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(poiSelected.size(), 0);
    QVERIFY(!panel->isVisible());
    const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    for (const QPoint first : {tapPoint, tapPoint + QPoint(80, 0)}) {
        QElapsedTimer clock;
        clock.start();
        tap(first);
        QTRY_VERIFY(map->property("pendingTapValid").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY2(clock.elapsed() < interval, "dialog closed after original deadline");
        tap(tapPoint);
        QVERIFY2(clock.elapsed() < interval, "fresh tap occurred after original deadline");
        QTRY_COMPARE_WITH_TIMEOUT(poiSelected.size(), 1, 5000);
        QTest::qWait(interval + 200);
        QCOMPARE(poiSelected.size(), 1);
        QCOMPARE(pointSelected.size(), 0);
        QCOMPARE(rulerChanged.size(), 0);
        QCOMPARE(map->zoom(), zoom);
        QCOMPARE(map->rulerDistance(), 0.0);
        QTRY_VERIFY(panel->isVisible());
        auto *selectedName = sceneItem(panel, QStringLiteral("placeName"));
        QVERIFY(selectedName);
        QVERIFY(selectedName->property("text").toString().contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive));
        map->clearSelectedPlace();
        poiSelected.clear();
        QTRY_VERIFY_WITH_TIMEOUT(ready(), 5000);
    }
    tap(tapPoint);
    QTRY_VERIFY_WITH_TIMEOUT(!poiSelected.isEmpty(), 5000);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(poiSelected.size(), 1);
    QTRY_VERIFY(panel->isVisible());
    auto *placeName = sceneItem(panel, QStringLiteral("placeName"));
    QVERIFY(placeName);
    const auto name = placeName->property("text").toString();
    const auto description = name + QStringLiteral(" / ") + panel->property("detail").toString();
    QVERIFY2(name.contains(QStringLiteral("Biergarten"), Qt::CaseInsensitive), qPrintable(description));
    QVERIFY(QLineF(panel->property("location").toPointF(), location).length() < 0.00005);
    saveScreenshot(window, QStringLiteral("phone-map-poi.png"));
    OsmAnd::Amenity contact(nullptr);
    const auto phone = QStringLiteral("+1 234");
    contact.decodedValuesOverride.insert(QStringLiteral("phone"), phone);
    const auto poiDescription = QStringLiteral("Historic <bridge> & riverside");
    contact.decodedValuesOverride.insert(QStringLiteral("description"), poiDescription);
    contact.decodedValuesOverride.insert(QStringLiteral("description:en"), QStringLiteral("English fallback"));
    contact.decodedValuesOverride.insert(QStringLiteral("description:fr"), QStringLiteral("Description française"));
    const auto originalLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::French));
    const auto frenchDescription = PoiInterpretation::details(contact).value(QStringLiteral("description")).toString();
    QLocale::setDefault(QLocale(QLocale::German));
    const auto defaultDescription = PoiInterpretation::details(contact).value(QStringLiteral("description")).toString();
    contact.decodedValuesOverride.remove(QStringLiteral("description"));
    const auto fallbackDescription = PoiInterpretation::details(contact).value(QStringLiteral("description")).toString();
    QLocale::setDefault(originalLocale);
    QCOMPARE(frenchDescription, QStringLiteral("Description française"));
    QCOMPARE(defaultDescription, poiDescription);
    QCOMPARE(fallbackDescription, QStringLiteral("English fallback"));
    contact.decodedValuesOverride.insert(QStringLiteral("description"), poiDescription);
    contact.decodedValuesOverride.remove(QStringLiteral("description:en"));
    contact.decodedValuesOverride.remove(QStringLiteral("description:fr"));
    QVERIFY(panel->setProperty("osmPoi", PoiInterpretation::details(contact)));
    auto *descriptionLabel = sceneItem(panel, QStringLiteral("poiDescription"));
    QTRY_VERIFY(descriptionLabel && descriptionLabel->isVisible());
    QCOMPARE(descriptionLabel->property("text").toString(), poiDescription);
    auto *copyDescription = sceneItem(panel, QStringLiteral("copyPoiDescription"));
    QVERIFY(copyDescription);
    revealControl(copyDescription);
    QGuiApplication::clipboard()->clear();
    copyDescription->forceActiveFocus();
    QTRY_VERIFY(copyDescription->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), poiDescription);
    const auto phoneButton = [panel] { return sceneItem(panel, QStringLiteral("poiContact-phone")); };
    QTRY_VERIFY(phoneButton() && phoneButton()->isVisible());
    revealControl(phoneButton());
    QVERIFY(!window->grabWindow().isNull());
    auto *phoneTarget = phoneButton();
    QVERIFY(phoneTarget && phoneTarget->isVisible() && phoneTarget->isEnabled());
    const auto position = sceneCenter(phoneTarget);
    QGuiApplication::clipboard()->clear();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), phone);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *copyContact = sceneItem(panel, QStringLiteral("copyPoiContact-phone"));
    QTRY_VERIFY(copyContact && copyContact->isVisible());
    revealControl(copyContact);
    QGuiApplication::clipboard()->clear();
    copyContact->forceActiveFocus();
    QTRY_VERIFY(copyContact->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), phone);
    const QVariantList contactChoices{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("+1 234")},
                    {QStringLiteral("url"), QStringLiteral("tel:+1234")}},
        QVariantMap{{QStringLiteral("text"), QStringLiteral("+1 567")},
                    {QStringLiteral("url"), QStringLiteral("tel:+1567")}}
    };
    QVERIFY(panel->setProperty("osmPoi", QVariantMap{
        {QStringLiteral("contacts"), QVariantList{
             QVariantMap{{QStringLiteral("kind"), QStringLiteral("phone")},
                         {QStringLiteral("text"), QStringLiteral("+1 234; +1 567")},
                         {QStringLiteral("choices"), contactChoices}}
         }}
    }));
    auto *multiChoiceContact = sceneItem(panel, QStringLiteral("poiContact-phone"));
    QTRY_VERIFY(multiChoiceContact && multiChoiceContact->isVisible());
    revealControl(multiChoiceContact);
    QVERIFY(multiChoiceContact->isEnabled());
    const auto multiChoicePosition = sceneCenter(multiChoiceContact);
    QTest::touchEvent(window, touch).press(0, multiChoicePosition, window);
    QTest::touchEvent(window, touch).release(0, multiChoicePosition, window);
    auto *contactChoicesDialog = window->findChild<QObject *>(QStringLiteral("poiContactChoices"));
    QVERIFY(contactChoicesDialog);
    QTRY_VERIFY(contactChoicesDialog->property("visible").toBool());
    QCOMPARE(contactChoicesDialog->property("choices").toList(), contactChoices);
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("+1 234")));
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("+1 567")));
    QVERIFY(visibleItemWithText(window, QStringLiteral("+1 234"))->isEnabled());
    QVERIFY(visibleItemWithText(window, QStringLiteral("+1 567"))->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(contactChoicesDialog, "close"));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    QVERIFY(layersReady(window));
    close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QTest::qWait(1500);
    const auto withoutLabels = mapImage(window);
    saveScreenshot(window, QStringLiteral("phone-map-poi-no-labels.png"));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("configureMapAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *configList = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(configList);
    const auto newEntries = configList->property("model").toList();
    int labelIndex = 0;
    while (labelIndex < newEntries.size() && !newEntries.at(labelIndex).toMap().value(QStringLiteral("poiLabels")).toBool())
        ++labelIndex;
    QVERIFY(labelIndex < newEntries.size());
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtBeginning"));
    QTRY_VERIFY(configList->property("atYBeginning").toBool());
    QTRY_VERIFY(!configList->property("moving").toBool());
    QVERIFY(configList->property("contentHeight").toReal() > configList->height());
    for (int attempt = 0; attempt < 12 && !configList->property("atYEnd").toBool(); ++attempt) {
        const auto before = configList->property("contentY").toReal();
        const auto start = configList->mapToScene(QPointF(configList->width() / 2, configList->height() * 0.82)).toPoint();
        const auto end = configList->mapToScene(QPointF(configList->width() / 2, configList->height() * 0.22)).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        // Give the list time to take the grab and receive subsequent movement.
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
            QTest::qWait(35);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!configList->property("moving").toBool()
                    && configList->property("contentY").toReal() > before);
    }
    QVERIFY(configList->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-scrolled-bottom.png"));
    QVERIFY(QMetaObject::invokeMethod(configList, "positionViewAtIndex", Q_ARG(int, labelIndex), Q_ARG(int, 2)));
    QQuickItem *labels = nullptr;
    QTRY_VERIFY((labels = sceneItem(window->contentItem(), QStringLiteral("showPoiLabels")))
                && labels->isVisible() && configList->contains(configList->mapFromScene(sceneCenter(labels))));
    QTRY_VERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-switch-unchecked.png"));
    auto *indicator = qvariant_cast<QQuickItem *>(labels->property("indicator"));
    QTRY_VERIFY(indicator && indicator->isVisible());
    for (const bool expected : {true, false, true}) {
        const auto position = sceneCenter(indicator);
        QVERIFY(labels->contains(labels->mapFromScene(position)));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(labels->property("pressed").toBool());
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_COMPARE(map->showPoiLabels(), expected);
        QTRY_COMPARE(labels->property("checked").toBool(), expected);
        QCOMPARE(settings.value(QStringLiteral("map/appearance/default/showPoiLabels")).toBool(), expected);
        if (expected)
            saveScreenshot(window, QStringLiteral("phone-configure-poi-labels-switch-checked.png"));
    }
    close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close);
    QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QTest::qWait(1500);
    const auto withLabels = mapImage(window);
    QVERIFY(!withoutLabels.isNull());
    QVERIFY(!withLabels.isNull());
    QVERIFY(withLabels != withoutLabels);
    saveScreenshot(window, QStringLiteral("phone-map-poi-labels.png"));
}
