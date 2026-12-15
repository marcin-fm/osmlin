#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "articles/OfflineArticleText.h"
#include "articles/TravelGuide.h"

#include <QQmlApplicationEngine>
#include <QFutureWatcher>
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

void MapViewTest::extractsOfflineArticleHeadingsAndSafeLinks()
{
    const auto structured = WikiArticle::fromTags({
        {QStringLiteral("content:en"),
         QStringLiteral("<p>Introduction</p><h2>History</h2><p>See "
                        "<a href=\"https://en.wikipedia.org/wiki/Port\">Port</a> and "
                        "<a href=\"javascript:alert(1)\">unsafe</a>.</p>")}
    }, {}, QStringLiteral("City"), QStringLiteral("en"));
    const auto text = structured.translations.value(QStringLiteral("en"));
    QCOMPARE(text.sections.size(), 2);
    QCOMPARE(text.sections.at(1).toMap().value(QStringLiteral("heading")).toString(), QStringLiteral("History"));
    QCOMPARE(text.links.size(), 1);
    QCOMPARE(text.links.first().toMap().value(QStringLiteral("url")).toString(),
             QStringLiteral("https://en.wikipedia.org/wiki/Port"));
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
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto fullyVisible = [window](QQuickItem *control) {
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto bounds = control->mapRectToScene(control->boundingRect());
        if (!QRectF(0, 0, window->width(), window->height()).contains(bounds))
            return false;
        for (auto *parent = control->parentItem(); parent; parent = parent->parentItem())
            if (parent->clip() && !parent->mapRectToScene(parent->boundingRect()).contains(bounds))
                return false;
        return true;
    };
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        return QTest::qWaitFor([&] { return fullyVisible(item(name)); })
            && CheckedTouch::tapControl(window, touch, item(name));
    };
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    map->search()->setCategory(QStringLiteral("osmwiki"));
    map->search()->setQuery(QStringLiteral("Monte Carlo"));
    QTRY_VERIFY(!map->search()->busy() && item("searchResult"));
    QVERIFY(map->search()->hasWikipedia(0));
    QVERIFY(tap("searchResult"));
    QTRY_VERIFY(item("readWikipedia") && item("readWikipedia")->isVisible());
    waitForLayers(window);
    QVERIFY(tap("readWikipedia"));
    QTRY_VERIFY(item("wikiArticlePage"));
    waitForLayers(window);
    const auto visibleBody = [&item] {
        auto *plain = item("wikiArticleBody");
        return plain && plain->isVisible() ? plain : item("wikiArticleSectionBody");
    };
    QTRY_VERIFY(visibleBody() && visibleBody()->isVisible());
    QVERIFY(!visibleBody()->property("text").toString().trimmed().isEmpty());
    const auto translations = item("wikiArticlePage")->property("translations").toMap();
    QVERIFY(translations.contains(QStringLiteral("en")));
    QCOMPARE(item("wikiArticleLanguage")->isVisible(), translations.size() > 1);
    saveScreenshot(window, QStringLiteral("phone-wikipedia.png"));

    QSignalSpy article(map, &MapView::wikipediaLoaded);
    map->lookupWikipedia({7.434, 43.747}, QStringLiteral("A POI with a different name"),
                         QStringLiteral("https://en.m.wikipedia.org/wiki/Monte_Carlo#History"));
    QTRY_COMPARE(article.size(), 1);
    QCOMPARE(article.first().at(0).toString(), QStringLiteral("en"));
    QCOMPARE(article.takeFirst().at(1).toMap().value(QStringLiteral("en")).toMap()
                 .value(QStringLiteral("title")).toString(), QStringLiteral("Monte Carlo"));
    const auto previousWatchers = map->findChildren<QFutureWatcherBase *>(QString(), Qt::FindDirectChildrenOnly);
    map->lookupWikipedia({7.427, 43.739}, QStringLiteral("This title is not in the map"));
    map->lookupWikipedia({7.434, 43.747}, QStringLiteral("A different name"), QStringLiteral("en:Monte_Carlo"));
    const auto currentWatchers = map->findChildren<QFutureWatcherBase *>(QString(), Qt::FindDirectChildrenOnly);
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
    map->lookupWikipedia({7.427, 43.739}, QStringLiteral("This title is not in the map"));
    QTRY_COMPARE(article.size(), 1);
    QVERIFY(article.first().at(1).toMap().isEmpty());

    auto articleWithLocation = translations;
    auto english = articleWithLocation.value(QStringLiteral("en")).toMap();
    english.insert(QStringLiteral("links"), QVariantList{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Show Monaco on the map")},
                    {QStringLiteral("url"), QStringLiteral("geo:43.739,7.427?z=16")}}});
    articleWithLocation.insert(QStringLiteral("en"), english);
    auto *wikiPage = item("wikiArticlePage");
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
    QTRY_VERIFY(item("wikiArticleLink0"));
    revealControl(item("wikiArticleLink0"));
    const auto linkPoint = sceneCenter(item("wikiArticleLink0"));
    QTest::touchEvent(window, touch).press(0, linkPoint, window);
    QTest::touchEvent(window, touch).release(0, linkPoint, window);
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QCOMPARE(item("returnToTravelArticle")->property("text").toString(),
             QStringLiteral("Return to Wikipedia article"));
    waitForLayers(window);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(tap("returnToTravelArticle"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(item("wikiArticlePage") && item("wikiArticlePage")->isVisible());
    QCOMPARE(item("wikiArticlePage")->property("translations").toMap(), articleWithLocation);
    QCOMPARE(item("wikiArticlePage")->property("language").toString(), QStringLiteral("en"));

    auto *returned = item("wikiArticlePage");
    QCOMPARE(layers->property("currentItem").value<QObject *>(), returned);
    QCOMPARE(returned->property("location").toPointF(), originalLocation);
    auto *back = returned->findChild<QObject *>(QStringLiteral("closeWikiArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QCOMPARE(returned->property("placeName").toString(), QStringLiteral("Previous article"));
    QCOMPARE(returned->property("translations").toMap(), translations);
    QCOMPARE(layers->property("depth").toInt(), 2);

    map->lookupWikipedia(monteCarlo, title, reference);
    QVERIFY(window->close());
    QTRY_VERIFY(!window->isVisible());
}
