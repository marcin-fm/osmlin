#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "articles/OfflineArticleText.h"
#include "articles/TravelGuide.h"
#include "articles/WikiArticle.h"
#include "articles/WikipediaLookup.h"

#include <QQmlApplicationEngine>
#include <QAccessible>
#include <QFutureWatcher>
#include <QQuickItem>
#include <QPointer>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::normalizesWikipediaLanguagesAndSuppressesNoopChanges()
{
    MapView map;
    const auto options = map.wikipediaLanguageOptions();
    QStringList supported;
    for (const auto &option : options) {
        const auto id = option.toMap().value(QStringLiteral("id")).toString();
        if (!id.isEmpty())
            supported.append(id);
    }
    supported.removeDuplicates();
    supported.sort();
    QVERIFY(supported.size() >= 2);

    const auto first = supported.constFirst();
    const auto last = supported.constLast();
    const auto unsupported = QStringLiteral("osmlin-unsupported-language");
    QVERIFY(!supported.contains(unsupported));

    QSignalSpy changed(&map, &MapView::wikipediaLanguagesChanged);
    map.setWikipediaLanguages({last, unsupported, first, last});
    QCOMPARE(map.wikipediaLanguages(), QStringList({first, last}));
    QCOMPARE(changed.size(), 1);

    map.setWikipediaLanguages({first, last});
    QCOMPARE(map.wikipediaLanguages(), QStringList({first, last}));
    QCOMPARE(changed.size(), 1);
}

void MapViewTest::offlineArticleLookupRejectsNullCollection()
{
    QVERIFY(WikiArticle::find(nullptr, {7.4, 43.7}, QStringLiteral("Monaco"), QStringLiteral("en"))
                .translations.isEmpty());
}

namespace {
class ArticleViewport
{
public:
    explicit ArticleViewport(QQuickWindow *window) : window(window) {}

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    bool tap(const char *name) const
    {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        return QTest::qWaitFor([&] { return fullyVisible(item(name)); })
            && CheckedTouch::tapControl(window, touch, item(name));
    }

    QQuickItem *visibleBody() const
    {
        auto *plain = item("wikiArticleBody");
        return plain && plain->isVisible() ? plain : item("wikiArticleSectionBody");
    }

    bool tapAfterRelayout(const char *name) const
    {
        // Article model changes create delegates and relayout the scroll view on the next frame.
        if (window->grabWindow().isNull())
            return false;
        auto *target = item(name);
        if (!target || !target->isVisible() || !target->isEnabled())
            return false;
        const auto point = sceneCenter(target);
        if (!window->contentItem()->contains(point))
            return false;
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    }

    void followFirstLink() const
    {
        revealControl(item("wikiArticleLink0"));
        const auto linkPoint = sceneCenter(item("wikiArticleLink0"));
        QTest::touchEvent(window, touch).press(0, linkPoint, window);
        QTest::touchEvent(window, touch).release(0, linkPoint, window);
    }

private:
    bool fullyVisible(QQuickItem *control) const
    {
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto bounds = control->mapRectToScene(control->boundingRect());
        if (!QRectF(0, 0, window->width(), window->height()).contains(bounds))
            return false;
        for (auto *parent = control->parentItem(); parent; parent = parent->parentItem())
            if (parent->clip() && !parent->mapRectToScene(parent->boundingRect()).contains(bounds))
                return false;
        return true;
    }

    QQuickWindow *window;
    QPointingDevice *touch = QTest::createTouchDevice();
};
}

void MapViewTest::readsOfflineArticleWithTouch()
{
    const auto wiki = qEnvironmentVariable("OSMLIN_TEST_WIKIPEDIA");
    const auto base = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (wiki.isEmpty() || base.isEmpty())
        QSKIP("Set OSMLIN_TEST_WIKIPEDIA and OSMLIN_TEST_MONACO to the regional Wikipedia and standard OBF files.");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853},
                                 {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList<QUrl> maps{QUrl::fromLocalFile(base), QUrl::fromLocalFile(wiki)};
    map->restoreMaps(maps, {7.427, 43.739}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
    const ArticleViewport view(window);
    QTRY_VERIFY(view.item("placeQuery"));
    QVERIFY(layersReady(window));
    map->search()->setCategory(QStringLiteral("osmwiki"));
    map->search()->setQuery(QStringLiteral("Monte Carlo"));
    QTRY_VERIFY(!map->search()->busy() && view.item("searchResult"));
    QVERIFY(map->search()->hasWikipedia(0));
    QVERIFY(view.tap("searchResult"));
    QTRY_VERIFY(view.item("readWikipedia") && view.item("readWikipedia")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(view.tap("readWikipedia"));
    QTRY_VERIFY(view.item("wikiArticlePage"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(view.visibleBody() && view.visibleBody()->isVisible());
    QVERIFY(!view.visibleBody()->property("text").toString().trimmed().isEmpty());
    const auto translations = view.item("wikiArticlePage")->property("translations").toMap();
    QVERIFY(translations.contains(QStringLiteral("en")));
    QCOMPARE(view.item("wikiArticleLanguage")->isVisible(), translations.size() > 1);
    saveScreenshot(window, QStringLiteral("phone-wikipedia.png"));

    auto *wikipediaLookup = map->wikipediaLookup();
    QSignalSpy article(wikipediaLookup, &WikipediaLookup::loaded);
    auto *activeWikiPage = view.item("wikiArticlePage");
    QVERIFY(activeWikiPage);
    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("Monte Carlo"), QStringLiteral("en:Monte_Carlo"));
    const auto cancelWatchers = wikipediaLookup->findChildren<QFutureWatcherBase *>();
    QVERIFY(!cancelWatchers.isEmpty());
    QPointer<QFutureWatcherBase> cancelledWatcher(cancelWatchers.constLast());
    QVERIFY(QMetaObject::invokeMethod(activeWikiPage, "linkLookupCancelled"));
    QTRY_VERIFY(cancelledWatcher.isNull());
    QCOMPARE(article.size(), 0);

    map->restoreMaps(maps, {7.427, 43.739}, 16);
    QVERIFY(map->mapsLoading());
    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("Monte Carlo"), QStringLiteral("en:Monte_Carlo"));
    QTRY_COMPARE(article.size(), 1);
    QVERIFY(article.takeFirst().at(1).toMap().contains(QStringLiteral("en")));
    QTRY_VERIFY(!map->mapsLoading());

    map->restoreMaps({QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.obf")))},
                     {7.427, 43.739}, 16);
    QTRY_VERIFY(!map->mapsLoading());
    QVERIFY(!map->error().isEmpty());
    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("Monte Carlo"), QStringLiteral("en:Monte_Carlo"));
    QTRY_COMPARE(article.size(), 1);
    QVERIFY(article.takeFirst().at(1).toMap().contains(QStringLiteral("en")));
    map->restoreMaps(maps, {7.427, 43.739}, 16);
    QTRY_VERIFY(!map->mapsLoading());

    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("A POI with a different name"),
                         QStringLiteral("https://en.m.wikipedia.org/wiki/Monte_Carlo#History"));
    QTRY_COMPARE(article.size(), 1);
    QCOMPARE(article.first().at(0).toString(), QStringLiteral("en"));
    QCOMPARE(article.takeFirst().at(1).toMap().value(QStringLiteral("en")).toMap()
                 .value(QStringLiteral("title")).toString(), QStringLiteral("Monte Carlo"));
    const auto previousWatchers = map->findChildren<QFutureWatcherBase *>();
    wikipediaLookup->lookup({7.427, 43.739}, QStringLiteral("This title is not in the map"));
    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("A different name"), QStringLiteral("en:Monte_Carlo"));
    const auto currentWatchers = wikipediaLookup->findChildren<QFutureWatcherBase *>();
    QList<QPointer<QFutureWatcherBase>> lookupWatchers;
    for (auto *watcher : currentWatchers) {
        if (!previousWatchers.contains(watcher))
            lookupWatchers.append(QPointer<QFutureWatcherBase>(watcher));
    }
    QCOMPARE(lookupWatchers.size(), 2);
    // The finished handler calls deleteLater(), so destruction proves both handlers ran.
    QTRY_VERIFY(lookupWatchers.at(0).isNull() && lookupWatchers.at(1).isNull());
    QCOMPARE(article.size(), 1);
    QCOMPARE(article.first().at(1).toMap().value(QStringLiteral("en")).toMap()
                  .value(QStringLiteral("title")).toString(), QStringLiteral("Monte Carlo"));
    QVERIFY(!article.takeFirst().at(1).toMap().isEmpty());
    const auto oldWatchers = map->findChildren<QFutureWatcherBase *>();
    wikipediaLookup->lookup({7.434, 43.747}, QStringLiteral("Monte Carlo"), QStringLiteral("en:Monte_Carlo"));
    const auto lookupWatchersBeforeMapChange = wikipediaLookup->findChildren<QFutureWatcherBase *>();
    QList<QPointer<QFutureWatcherBase>> invalidatedWatchers;
    for (auto *watcher : lookupWatchersBeforeMapChange) {
        if (!oldWatchers.contains(watcher))
            invalidatedWatchers.append(QPointer<QFutureWatcherBase>(watcher));
    }
    QCOMPARE(invalidatedWatchers.size(), 1);
    map->restoreMaps({QUrl::fromLocalFile(base)}, {7.427, 43.739}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{QUrl::fromLocalFile(base)});
    QTRY_VERIFY(invalidatedWatchers.constFirst().isNull());
    QCOMPARE(article.size(), 0);
    map->restoreMaps(maps, {7.427, 43.739}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    const auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(wiki);
    const QPointF monteCarlo(7.434, 43.747);
    const auto title = QStringLiteral("Monte Carlo");
    const auto language = QStringLiteral("en");
    const auto reference = QStringLiteral("en:Monte_Carlo");
    const auto controller = std::make_shared<OsmAnd::SimpleQueryController>();
    controller->abort();
    QVERIFY(WikiArticle::find(collection, monteCarlo, title, language, reference, controller)
                .translations.isEmpty());
    QVERIFY(!WikiArticle::find(collection, monteCarlo, title, language, reference)
                 .translations.isEmpty());
    wikipediaLookup->lookup({7.427, 43.739}, QStringLiteral("This title is not in the map"));
    QTRY_COMPARE(article.size(), 1);
    QVERIFY(article.first().at(1).toMap().isEmpty());

    auto articleWithLocation = translations;
    auto english = articleWithLocation.value(QStringLiteral("en")).toMap();
    english.insert(QStringLiteral("links"), QVariantList{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Show Monaco on the map")},
                    {QStringLiteral("url"), QStringLiteral("geo:43.739,7.427?z=16")}}});
    articleWithLocation.insert(QStringLiteral("en"), english);
    auto *wikiPage = view.item("wikiArticlePage");
    QVERIFY(QMetaObject::invokeMethod(wikiPage, "showArticle", Q_ARG(QString, QStringLiteral("en")),
                                      Q_ARG(QVariant, QVariant(articleWithLocation))));
    const auto originalLocation = wikiPage->property("location").toPointF();
    QVERIFY(!originalLocation.isNull());
    const QVariantMap previous{{QStringLiteral("placeName"), QStringLiteral("Previous article")},
                               {QStringLiteral("language"), QStringLiteral("en")},
                               {QStringLiteral("translations"), translations},
                               {QStringLiteral("scrollY"), 0}};
    QVERIFY(wikiPage->setProperty("history", QVariantList{previous}));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_VERIFY(view.item("wikiArticleLink0"));
    view.followFirstLink();
    QTRY_VERIFY(view.item("returnToTravelArticle") && view.item("returnToTravelArticle")->isVisible());
    QCOMPARE(view.item("returnToTravelArticle")->property("text").toString(),
             QStringLiteral("Return to Wikipedia article"));
    QVERIFY(layersReady(window));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(view.tap("returnToTravelArticle"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(view.item("wikiArticlePage") && view.item("wikiArticlePage")->isVisible());
    QCOMPARE(view.item("wikiArticlePage")->property("translations").toMap(), articleWithLocation);
    QCOMPARE(view.item("wikiArticlePage")->property("language").toString(), QStringLiteral("en"));

    auto *returned = view.item("wikiArticlePage");
    QCOMPARE(layers->property("currentItem").value<QObject *>(), returned);
    QCOMPARE(returned->property("location").toPointF(), originalLocation);
    auto *back = returned->findChild<QObject *>(QStringLiteral("closeWikiArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QCOMPARE(returned->property("placeName").toString(), QStringLiteral("Previous article"));
    QCOMPARE(returned->property("translations").toMap(), translations);
    QCOMPARE(layers->property("depth").toInt(), 2);

    wikipediaLookup->lookup(monteCarlo, title, reference);
    QVERIFY(window->close());
    QTRY_VERIFY(!window->isVisible());
}

void MapViewTest::browsesWikipediaContentsAndLinksWithTouch()
{
    QQmlApplicationEngine engine;
    engine.loadData(R"(
        import QtQuick
        import QtQuick.Controls
        import Osmlin

        ApplicationWindow {
            width: 390
            height: 720
            visible: true

            WikiArticlePage {
                anchors.fill: parent
                placeName: "Monte Carlo"
                downloadsAvailable: false
                location: Qt.point(7.434, 43.747)
                guide: null
                onLinkedArticleRequested: showArticle("en", ({}))
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/WikiArticleTouchTest.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const ArticleViewport article(window);
    QTRY_VERIFY(article.item("wikiArticlePage"));
    auto *page = article.item("wikiArticlePage");
    auto *loading = article.item("wikiArticleLoading");
    QVERIFY(loading && loading->isVisible());
    auto *loadingAccessible = QAccessible::queryAccessibleInterface(loading);
    QVERIFY(loadingAccessible);
    QCOMPARE(loadingAccessible->text(QAccessible::Name),
             QStringLiteral("Looking for an offline Wikipedia article"));
    const QVariantMap translation{
        {QStringLiteral("title"), QStringLiteral("Monte Carlo")},
        {QStringLiteral("sections"), OfflineArticleText::sections(
            QStringLiteral("<p>Introduction</p><h2>History</h2><p>The city</p>"))},
        {QStringLiteral("links"), OfflineArticleText::links(
            QStringLiteral("<a href=\"https://en.wikipedia.org/wiki/Missing\">Missing</a>"
                           "<a href=\"https://example.test/\">External</a>"))}
    };
    const QVariant translations = QVariantMap{{QStringLiteral("en"), translation}};
    QVERIFY(QMetaObject::invokeMethod(page, "showArticle", Q_ARG(QString, QStringLiteral("en")),
                                      Q_ARG(QVariant, translations)));
    QTRY_VERIFY(!loading->isVisible());
    QTRY_VERIFY(article.item("wikiArticleSectionHeading1") && article.item("wikiArticleSectionHeading1")->isVisible());
    auto *headingAccessible = QAccessible::queryAccessibleInterface(article.item("wikiArticleSectionHeading1"));
    QVERIFY(headingAccessible);
    QCOMPARE(headingAccessible->role(), QAccessible::Heading);
    QCOMPARE(headingAccessible->text(QAccessible::Name), QStringLiteral("History"));
    QTRY_VERIFY(article.item("wikiArticleContents") && article.item("wikiArticleContents")->isVisible());
    auto *outline = page->findChild<QObject *>(QStringLiteral("wikiArticleOutline"));
    QVERIFY(outline);
    QVERIFY(article.tapAfterRelayout("wikiArticleContents"));
    QTRY_VERIFY(outline->property("opened").toBool());
    QTRY_VERIFY(article.item("wikiArticleHeading0") && article.item("wikiArticleHeading0")->isVisible());
    QVERIFY(article.tapAfterRelayout("wikiArticleHeading0"));
    QTRY_VERIFY(!outline->property("visible").toBool());
    QVERIFY(article.tapAfterRelayout("wikiArticleLink1"));
    auto *external = page->findChild<QObject *>(QStringLiteral("wikiExternalLink"));
    QTRY_VERIFY(external && external->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!external->property("visible").toBool());
    QVERIFY(article.tapAfterRelayout("wikiArticleLink0"));
    QTRY_VERIFY(article.item("wikiArticleUnavailable") && article.item("wikiArticleUnavailable")->isVisible());
    auto *back = page->findChild<QObject *>(QStringLiteral("closeWikiArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QCOMPARE(page->property("title").toString(), QStringLiteral("Monte Carlo"));
    QTRY_VERIFY(article.item("wikiArticleContents") && article.item("wikiArticleContents")->isVisible());
}

void MapViewTest::showsWikipediaLayerWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    const auto originalProfile = profiles.active();

    QQmlApplicationEngine engine;
    auto *window = MapViewTestSupport::loadMainWindow(engine, {
        {"width", 390}, {"height", 720}, {"profiles", QVariant::fromValue(&profiles)},
        {"plugins", QVariant::fromValue(&plugins)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->zoom(), 16);
    map->setPoiCategories({QStringLiteral("tourism")});
    QVERIFY(map->wikipediaEnabled());
    QVERIFY(!map->showWikipedia());

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size() && !entries.at(index).toMap().value(QStringLiteral("wikipedia")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
    window->grabWindow();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled()
                     && QRect(QPoint(), window->size()).contains(sceneCenter(item(name))), name);
        QVERIFY(CheckedTouch::tapControl(window, touch, item(name)));
    };
    tap("showWikipedia");
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(map->showWikipedia());
    QCOMPARE(map->poiCategories(), QStringList{QStringLiteral("tourism")});
    saveScreenshot(window, QStringLiteral("phone-wikipedia-layer.png"));

    bool capturedLanguages = false;
    const auto controlFits = [window, &item](const char *name) {
        const auto *control = item(name);
        return control && control->isVisible()
               && QRectF(QPointF(), QSizeF(window->size())).contains(
                   control->mapRectToScene(QRectF(0, 0, control->width(), control->height())));
    };
    const auto chooseEnglish = [&] {
        QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)));
        window->grabWindow();
        tap("configureWikipediaLanguages");
        QVERIFY(!QTest::currentTestFailed());
        if (!capturedLanguages) {
            auto *dialog = window->findChild<QObject *>(QStringLiteral("wikipediaLanguagesDialog"));
            QTRY_VERIFY(dialog && dialog->property("opened").toBool()
                        && controlFits("wikipediaLanguageList")
                        && controlFits("wikipediaLanguageSearch")
                        && controlFits("cancelWikipediaLanguages")
                        && controlFits("applyWikipediaLanguages"));
            auto *languageList = item("wikipediaLanguageList");
            QTRY_VERIFY(languageList && languageList->property("count").toInt() > 0
                        && languageList->width() > 0 && languageList->height() > 0);
            saveScreenshot(window, QStringLiteral("phone-wikipedia-languages-initial.png"));
            const QPoint start = languageList->mapToScene({languageList->width() * 0.5,
                                                          languageList->height() * 0.8}).toPoint();
            const int distance = qRound(languageList->height() * 0.65);
            for (int attempt = 0; attempt < 30 && !languageList->property("atYEnd").toBool(); ++attempt) {
                QTest::touchEvent(window, touch).press(0, start, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).move(0, start - QPoint(0, distance / 2), window);
                QTest::qWait(50);
                const auto end = start - QPoint(0, distance);
                QTest::touchEvent(window, touch).move(0, end, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).release(0, end, window);
                QTRY_VERIFY(!languageList->property("moving").toBool());
            }
            QVERIFY(languageList->property("atYEnd").toBool());
            saveScreenshot(window, QStringLiteral("phone-wikipedia-languages-bottom.png"));
            capturedLanguages = true;
        }
        tap("wikipediaLanguageSearch");
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY(item("wikipediaLanguageSearch")
                    && item("wikipediaLanguageSearch")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_E);
        QTest::keyClick(window, Qt::Key_N);
        window->grabWindow();
        QTRY_VERIFY(item("wikipediaLanguage-en") && item("wikipediaLanguage-en")->isVisible());
        QVERIFY(!item("wikipediaLanguage-en")->property("checked").toBool());
        QCOMPARE(map->wikipediaLanguages(), QStringList{});
        tap("wikipediaLanguage-en");
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY(item("wikipediaLanguage-en") && item("wikipediaLanguage-en")->property("checked").toBool());
        QCOMPARE(map->wikipediaLanguages(), QStringList{});
    };
    chooseEnglish();
    QVERIFY(!QTest::currentTestFailed());
    tap("cancelWikipediaLanguages");
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(map->wikipediaLanguages(), QStringList{});
    QTRY_VERIFY(!item("wikipediaLanguageList") || !item("wikipediaLanguageList")->isVisible());
    chooseEnglish();
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(window, QStringLiteral("phone-wikipedia-languages.png"));
    tap("applyWikipediaLanguages");
    QVERIFY(!QTest::currentTestFailed());
    QTRY_COMPARE(map->wikipediaLanguages(), QStringList{QStringLiteral("en")});

    profiles.setActive(originalProfile == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QVERIFY(!map->showWikipedia());
    QCOMPARE(map->wikipediaLanguages(), QStringList{});
    profiles.setActive(originalProfile);
    QVERIFY(map->showWikipedia());
    QCOMPARE(map->wikipediaLanguages(), QStringList{QStringLiteral("en")});
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.wikipedia"), false));
    QTRY_VERIFY(!map->wikipediaEnabled());
    QTRY_VERIFY(!item("showWikipedia") || !item("showWikipedia")->isVisible());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.wikipedia"), true));
    QTRY_VERIFY(map->wikipediaEnabled());
    QVERIFY(map->showWikipedia());
}
