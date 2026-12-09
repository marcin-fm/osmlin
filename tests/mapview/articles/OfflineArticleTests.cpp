#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "articles/TravelGuide.h"
#include "tracks/Tracks.h"
#include "articles/OfflineArticleText.h"

#include <QAccessible>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::cachesArticleImagesWithPolicy()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    bool wifi = false;
    guide.setImageWifiProvider([&wifi] { return wifi; });
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int requests = 0;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->readAll().contains("\r\n\r\n"))
                    return;
                ++requests;
                const auto png = QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/lXcAAAAASUVORK5CYII=");
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: " + QByteArray::number(png.size()) + "\r\nConnection: close\r\n\r\n" + png);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    });
    const QUrl origin(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
    const auto url = origin.resolved(QUrl(QStringLiteral("/image.png"))).toString();
    QCOMPARE(guide.imageDownloadPolicy(), 2);
    wifi = true;
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(guide.cachedArticleImage(QStringLiteral("data:image/svg+xml;base64,PHN2Zy8+")).isEmpty());
    QTest::qWait(50);
    QCOMPARE(requests, 0);
    guide.setImageFixtureOrigin(origin);
    wifi = false;
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QCoreApplication::processEvents();
    QCOMPARE(requests, 0);
    wifi = true;
    QSignalSpy finished(&guide, &TravelGuide::articleImageChanged);
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(requests, 1);
    QVERIFY(guide.cachedArticleImage(url).isLocalFile());
    guide.setImageDownloadPolicy(0);
    wifi = false;
    QVERIFY(guide.cachedArticleImage(url).isLocalFile());
    QVERIFY(guide.cachedArticleImage(url + QStringLiteral("?new")).isEmpty());
    QCOMPARE(requests, 1);
    TravelGuide reopened(settings);
    reopened.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    reopened.setImageFixtureOrigin(origin);
    QCOMPARE(reopened.imageDownloadPolicy(), 0);
    QVERIFY(reopened.cachedArticleImage(url).isLocalFile());
    QVERIFY(reopened.cachedArticleImage(QStringLiteral("file:///etc/passwd")).isEmpty());
}

void MapViewTest::selectsOfflineArticleLanguage()
{
    const QHash<QString, QString> tags{
        {QStringLiteral("content"), QStringLiteral("<p>City &amp; port</p><img src=\"https://example.test/port.png\">")},
        {QStringLiteral("content:fr"), QStringLiteral("Ville et port")},
        {QStringLiteral("content:de"), QStringLiteral("Eine Stadt und ein großer Hafen")},
    };
    const QHash<QString, QString> names{{QStringLiteral("fr"), QStringLiteral("Le Port")}};
    const auto french = WikiArticle::fromTags(tags, names, QStringLiteral("The Port"), QStringLiteral("fr"));
    QCOMPARE(french.language, QStringLiteral("fr"));
    QCOMPARE(french.translations.value(french.language).title, QStringLiteral("Le Port"));
    QCOMPARE(french.translations.value(QStringLiteral("en")).body,
             QStringLiteral("City & port"));
    const auto fallback = WikiArticle::fromTags(tags, names, {}, QStringLiteral("pt"));
    QCOMPARE(fallback.language, QStringLiteral("en"));
    auto withoutEnglish = tags;
    withoutEnglish.remove(QStringLiteral("content"));
    QCOMPARE(WikiArticle::fromTags(withoutEnglish, names, {}, QStringLiteral("pt")).language, QStringLiteral("de"));
    QVERIFY(WikiArticle::fromTags({{QStringLiteral("wikipedia"), QStringLiteral("en:City")}}, {}, {}, {})
               .translations.isEmpty());
    QVERIFY(WikiArticle::find(nullptr, {7.4, 43.7}, QStringLiteral("Monaco"), QStringLiteral("en"))
               .translations.isEmpty());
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
    const auto tap = [window, touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        revealControl(control);
        QTest::qWait(100);
        const auto bounds = control->mapRectToScene(control->boundingRect());
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(bounds));
        for (auto *parent = control->parentItem(); parent; parent = parent->parentItem())
            if (parent->clip())
                QVERIFY(parent->mapRectToScene(parent->boundingRect()).contains(bounds));
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("placeQuery"));
    waitForLayers(window);
    map->search()->setCategory(QStringLiteral("osmwiki"));
    map->search()->setQuery(QStringLiteral("Monte Carlo"));
    QTRY_VERIFY(!map->search()->busy() && item("searchResult"));
    QVERIFY(map->search()->hasWikipedia(0));
    tap(item("searchResult"));
    QTRY_VERIFY(item("readWikipedia") && item("readWikipedia")->isVisible());
    waitForLayers(window);
    tap(item("readWikipedia"));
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
    map->lookupWikipedia({7.434, 43.747}, QStringLiteral("A different name"), QStringLiteral("en:Monte_Carlo"));
    QTRY_COMPARE(article.size(), 1);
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
    QTRY_VERIFY(item("wikiArticleLink0"));
    revealControl(item("wikiArticleLink0"));
    const auto linkPoint = sceneCenter(item("wikiArticleLink0"));
    QTest::touchEvent(window, touch).press(0, linkPoint, window);
    QTest::touchEvent(window, touch).release(0, linkPoint, window);
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QCOMPARE(item("returnToTravelArticle")->property("text").toString(),
             QStringLiteral("Return to Wikipedia article"));
    waitForLayers(window);
    tap(item("returnToTravelArticle"));
    QTRY_VERIFY(item("wikiArticlePage") && item("wikiArticlePage")->isVisible());
    QCOMPARE(item("wikiArticlePage")->property("translations").toMap(), articleWithLocation);
    QCOMPARE(item("wikiArticlePage")->property("language").toString(), QStringLiteral("en"));

    map->lookupWikipedia(monteCarlo, title, reference);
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
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("wikiArticlePage"));
    auto *page = item("wikiArticlePage");
    auto *loading = item("wikiArticleLoading");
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
    QTRY_VERIFY(item("wikiArticleSectionHeading1") && item("wikiArticleSectionHeading1")->isVisible());
    auto *headingAccessible = QAccessible::queryAccessibleInterface(item("wikiArticleSectionHeading1"));
    QVERIFY(headingAccessible);
    QCOMPARE(headingAccessible->role(), QAccessible::Heading);
    QCOMPARE(headingAccessible->text(QAccessible::Name), QStringLiteral("History"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *target = item(name);
        QVERIFY2(target && target->isVisible(), name);
        // Article model changes create delegates and relayout the scroll view on the next frame.
        const auto frame = window->grabWindow();
        QVERIFY(!frame.isNull());
        const auto point = sceneCenter(target);
        QVERIFY2(window->contentItem()->contains(point), name);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("wikiArticleContents") && item("wikiArticleContents")->isVisible());
    auto *outline = page->findChild<QObject *>(QStringLiteral("wikiArticleOutline"));
    QVERIFY(outline);
    tap("wikiArticleContents");
    QTRY_VERIFY(outline->property("opened").toBool());
    QTRY_VERIFY(item("wikiArticleHeading0") && item("wikiArticleHeading0")->isVisible());
    tap("wikiArticleHeading0");
    QTRY_VERIFY(!outline->property("visible").toBool());
    tap("wikiArticleLink1");
    auto *external = page->findChild<QObject *>(QStringLiteral("wikiExternalLink"));
    QTRY_VERIFY(external && external->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!external->property("visible").toBool());
    tap("wikiArticleLink0");
    QTRY_VERIFY(item("wikiArticleUnavailable") && item("wikiArticleUnavailable")->isVisible());
    auto *back = page->findChild<QObject *>(QStringLiteral("closeWikiArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QCOMPARE(page->property("title").toString(), QStringLiteral("Monte Carlo"));
    QTRY_VERIFY(item("wikiArticleContents") && item("wikiArticleContents")->isVisible());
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
    waitForLayers(window);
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
    QTRY_VERIFY(item("showWikipedia") && item("showWikipedia")->isVisible()
                && QRect(QPoint(), window->size()).contains(sceneCenter(item("showWikipedia"))));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled()
                     && QRect(QPoint(), window->size()).contains(sceneCenter(item(name))), name);
        const auto point = sceneCenter(item(name));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap("showWikipedia");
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
            QTRY_VERIFY(item("wikipediaLanguageList") && item("wikipediaLanguageList")->isVisible());
            auto *languageList = item("wikipediaLanguageList");
            QTRY_VERIFY(controlFits("wikipediaLanguageSearch")
                        && controlFits("cancelWikipediaLanguages")
                        && controlFits("applyWikipediaLanguages"));
            QTest::qWait(300);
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
        QTRY_VERIFY(item("wikipediaLanguageSearch")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_E);
        QTest::keyClick(window, Qt::Key_N);
        window->grabWindow();
        tap("wikipediaLanguage-en");
        QTRY_VERIFY(item("wikipediaLanguage-en") && item("wikipediaLanguage-en")->property("checked").toBool());
    };
    chooseEnglish();
    QVERIFY(!QTest::currentTestFailed());
    tap("cancelWikipediaLanguages");
    QCOMPARE(map->wikipediaLanguages(), QStringList{});
    QTRY_VERIFY(!item("wikipediaLanguageList") || !item("wikipediaLanguageList")->isVisible());
    chooseEnglish();
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(window, QStringLiteral("phone-wikipedia-languages.png"));
    tap("applyWikipediaLanguages");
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

void MapViewTest::storesOfflineTravelArticles()
{
    const auto images = OfflineArticleText::images(QStringLiteral(
        "<p>Text</p><img src=\"data:image/png;base64,aGVsbG8=\" alt=\"Dock\">"
        "<img src=\"https://example.test/remote.png\" alt=\"Remote\">"
        "<img src=\"file:///etc/passwd\" alt=\"Local\">"));
    QCOMPARE(images.size(), 3);
    QCOMPARE(images.at(0).toMap().value(QStringLiteral("source")).toString(),
             QStringLiteral("data:image/png;base64,aGVsbG8="));
    QCOMPARE(images.at(0).toMap().value(QStringLiteral("alt")).toString(), QStringLiteral("Dock"));
    QCOMPARE(images.at(1).toMap().value(QStringLiteral("source")).toString(),
             QStringLiteral("https://example.test/remote.png"));
    QVERIFY(images.at(2).toMap().value(QStringLiteral("source")).toString().isEmpty());
    const auto unsafeImages = OfflineArticleText::images(QStringLiteral(
        "<img src=\"data:image/svg+xml;base64,PHN2Zy8+\" alt=\"SVG\">"
        "<img src=\"data:image/png;base64,***\" alt=\"Invalid\">"));
    QCOMPARE(unsafeImages.size(), 2);
    QVERIFY(unsafeImages.at(0).toMap().value(QStringLiteral("source")).toString().isEmpty());
    QVERIFY(unsafeImages.at(1).toMap().value(QStringLiteral("source")).toString().isEmpty());
    const auto links = OfflineArticleText::links(
        QStringLiteral("<a href=\"https://example.test/visit\">Visit</a>"
                       "<a href=\"http://example.test/info\">More info</a>"
                       "<a href=\"geo:56.93,24.16?z=14\">Map</a>"
                       "<a href=\"geo:100,200\">Invalid map</a>"
                       "<a href=\"javascript:alert(1)\">unsafe</a>"
                       "<a href=\"intent://example.test\">privileged</a>"
                       "<a href=\"https://user:pass@example.test/private\">credentials</a>"));
    QCOMPARE(links.size(), 3);
    QCOMPARE(links.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Visit"));
    QCOMPARE(links.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/visit"));
    QCOMPARE(links.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://example.test/info"));
    QCOMPARE(links.at(2).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("geo:56.93,24.16?z=14"));
    const auto styledLinks = OfflineArticleText::links(
        QStringLiteral("<a href=\"/wiki/Other_Docks\">Other <b>Docks</b></a>"
                       " and <a href=\"/wiki/Other_Docks\">again</a>"),
        QStringLiteral("https://en.wikivoyage.org"));
    QCOMPARE(styledLinks.size(), 2);
    QCOMPARE(styledLinks.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Other Docks"));
    QCOMPARE(styledLinks.at(0).toMap().value(QStringLiteral("url")).toString(),
             QStringLiteral("https://en.wikivoyage.org/wiki/Other_Docks"));

    const QHash<QString, QString> tags{
        {QStringLiteral("route_id"), QStringLiteral("Q42")},
        {QStringLiteral("image_title"), QStringLiteral("Harbour.jpg")},
        {QStringLiteral("description:en"), QStringLiteral("<p>Docks &amp; piers</p>"
            "<img src=\"data:image/png;base64,aGVsbG8=\" alt=\"Dock\">"
            "<img src=\"https://example.test/port.png\">"
            "<a href=\"/wiki/Other_Docks\">Other docks</a>")},
        {QStringLiteral("content:en"), QStringLiteral("Must not replace the description")},
        {QStringLiteral("is_part:fr"), QStringLiteral("Côte")},
        {QStringLiteral("content:fr"), QStringLiteral("Docks en français")},
        {QStringLiteral("description:de"), QStringLiteral("<a href=\"https://example.test/visit\">Hafen</a> und Molen")},
    };
    const QPointF location(24.16, 56.93);
    const auto article = TravelGuide::fromTags(tags, {{QStringLiteral("fr"), QStringLiteral("Les Docks")}},
                                               QStringLiteral("Docks"), QStringLiteral("fr"), location);
    QCOMPARE(article.value(QStringLiteral("id")).toString(), QStringLiteral("Q42"));
    const auto englishMedia = article.value(QStringLiteral("translations")).toMap()
                                  .value(QStringLiteral("en")).toMap();
    const auto travelImages = englishMedia.value(QStringLiteral("images")).toList();
    QCOMPARE(travelImages.size(), 3);
    QCOMPARE(travelImages.first().toMap().value(QStringLiteral("alt")).toString(), QStringLiteral("Harbour.jpg"));
    QVERIFY(travelImages.first().toMap().value(QStringLiteral("source")).toString()
                .startsWith(QStringLiteral("https://upload.wikimedia.org/wikipedia/commons/thumb/")));
    QCOMPARE(englishMedia.value(QStringLiteral("imageCount")).toInt(), 3);
    QCOMPARE(article.value(QStringLiteral("title")).toString(), QStringLiteral("Les Docks"));
    QCOMPARE(article.value(QStringLiteral("parent")).toString(), QStringLiteral("Côte"));
    QCOMPARE(article.value(QStringLiteral("location")).toPointF(), location);
    QCOMPARE(article.value(QStringLiteral("languages")).toStringList(), (QStringList{QStringLiteral("fr"),
             QStringLiteral("en"), QStringLiteral("de")}));
    const auto translations = article.value(QStringLiteral("translations")).toMap();
    QVERIFY(translations.value(QStringLiteral("en")).toMap().value(QStringLiteral("body")).toString()
                .contains(QStringLiteral("Docks & piers")));
    QCOMPARE(translations.value(QStringLiteral("fr")).toMap().value(QStringLiteral("body")).toString(),
             QStringLiteral("Docks en français"));
    const auto articleLinks = translations.value(QStringLiteral("de")).toMap()
                                  .value(QStringLiteral("links")).toList();
    QCOMPARE(articleLinks.size(), 1);
    QCOMPARE(articleLinks.constFirst().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Hafen"));
    const auto structured = TravelGuide::fromTags({
        {QStringLiteral("content:fr"), QStringLiteral("<p>Introduction</p><h2>À voir</h2>"
                                                       "<p>Le quai</p><h3>Musées</h3><p>Le musée</p>")}
    }, {}, QStringLiteral("Docks"), QStringLiteral("fr"), location);
    const auto sections = structured.value(QStringLiteral("translations")).toMap()
                              .value(QStringLiteral("fr")).toMap().value(QStringLiteral("sections")).toList();
    QCOMPARE(sections.size(), 3);
    QCOMPARE(sections.first().toMap().value(QStringLiteral("body")).toString(), QStringLiteral("Introduction"));
    QCOMPARE(sections.at(1).toMap().value(QStringLiteral("heading")).toString(), QStringLiteral("À voir"));
    QCOMPARE(sections.at(2).toMap().value(QStringLiteral("level")).toInt(), 3);
    QCOMPARE(sections.at(2).toMap().value(QStringLiteral("body")).toString(), QStringLiteral("Le musée"));
    const auto fallback = TravelGuide::fromTags(tags, {}, QStringLiteral("Docks"), QStringLiteral("pl"), location);
    QCOMPARE(fallback.value(QStringLiteral("languages")).toStringList().constFirst(), QStringLiteral("en"));
    QVERIFY(TravelGuide::fromTags({}, {}, QStringLiteral("Docks"), {}, location).isEmpty());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("travel.ini"));
    {
        QSettings settings(path, QSettings::IniFormat);
        TravelGuide guide(settings);
        QVERIFY(!guide.addBook(QUrl(QStringLiteral("https://example.test/guide.travel.obf"))));
        QVERIFY(!guide.error().isEmpty());
        const auto wrongFile = directory.filePath(QStringLiteral("not-a-guide.travel.obf"));
        QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), wrongFile));
        QVERIFY(!guide.addBook(QUrl::fromLocalFile(wrongFile)));
        QVERIFY(guide.books().isEmpty());
        guide.setSaved(article, true);
        guide.setSaved(article, true);
        QCOMPARE(guide.saved().size(), 1);
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        TravelGuide guide(settings);
        QCOMPARE(guide.saved(), QVariantList{article});
        const auto savedEnglish = guide.saved().constFirst().toMap().value(QStringLiteral("translations"))
                                      .toMap().value(QStringLiteral("en")).toMap();
        const auto savedImages = savedEnglish.value(QStringLiteral("images")).toList();
        QCOMPARE(savedImages.size(), 3);
        QCOMPARE(savedImages.first().toMap().value(QStringLiteral("alt")).toString(), QStringLiteral("Harbour.jpg"));
        QCOMPARE(savedImages.at(1).toMap().value(QStringLiteral("source")).toString(),
                 QStringLiteral("data:image/png;base64,aGVsbG8="));
        QCOMPARE(savedEnglish.value(QStringLiteral("links")).toList().constFirst().toMap()
                     .value(QStringLiteral("url")).toString(), QStringLiteral("https://en.wikivoyage.org/wiki/Other_Docks"));
        QSignalSpy resolved(&guide, &TravelGuide::articleLinkResolved);
        guide.resolveArticleLink(QUrl(QStringLiteral("https://fr.wikivoyage.org/wiki/Les_Docks#Port")));
        QCOMPARE(resolved.size(), 1);
        QCOMPARE(resolved.takeFirst().at(1).toMap(), article);
        guide.resolveArticleLink(QUrl(QStringLiteral("https://de.wikivoyage.org/wiki/Les_Docks")));
        QCOMPARE(resolved.takeFirst().at(1).toMap(), QVariantMap{});
        guide.resolveArticleLink(QUrl(QStringLiteral("https://example.test/wiki/Les_Docks")));
        QCOMPARE(resolved.takeFirst().at(1).toMap(), QVariantMap{});
        guide.setSaved(article, false);
        QVERIFY(guide.saved().isEmpty());
    }
    QSettings settings(path, QSettings::IniFormat);
    TravelGuide guide(settings);
    QVERIFY(guide.saved().isEmpty());
    QVERIFY(guide.cachedArticleImage(images.at(1).toMap().value(QStringLiteral("source")).toString()).isEmpty());
}

void MapViewTest::readsTravelGuideWithTouch()
{
    const QUrl book = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TRAVEL_FIXTURE));
    const QLocale previousLocale;
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    QVERIFY2(guide.addBook(book), qPrintable(guide.error()));
    QVERIFY(guide.addBook(book));
    QCOMPARE(guide.books().size(), 1);
    TravelGuide restored(settings);
    QCOMPARE(restored.books(), guide.books());
    guide.search({}, {-1.089, 50.8123});
    QTRY_VERIFY(!guide.busy());
    QCOMPARE(guide.results().size(), 1);
    QCOMPARE(guide.results().constFirst().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    guide.search(QStringLiteral("D"), {-1.089, 50.8123});
    QTRY_VERIFY(!guide.busy());
    QVERIFY(guide.results().isEmpty());
    guide.search(QStringLiteral("Docks"), {-1.089, 50.8123});
    QTRY_VERIFY(!guide.busy());
    QCOMPARE(guide.results().size(), 1);
    const QUrl localLink(QStringLiteral("https://en.m.wikivoyage.org/wiki/Docks#See"));
    const QUrl missingLink(QStringLiteral("https://en.wikivoyage.org/wiki/No_such_destination"));
    const QUrl externalLink(QStringLiteral("https://example.test/wiki/Docks"));
    QSignalSpy resolved(&guide, &TravelGuide::articleLinkResolved);
    guide.resolveArticleLink(localLink);
    QTRY_COMPARE(resolved.size(), 1);
    QCOMPARE(resolved.constLast().at(0).toUrl(), localLink);
    QCOMPARE(resolved.constLast().at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    guide.resolveArticleLink(missingLink);
    QTRY_COMPARE(resolved.size(), 2);
    QCOMPARE(resolved.constLast().at(0).toUrl(), missingLink);
    QVERIFY(resolved.constLast().at(1).toMap().isEmpty());
    guide.resolveArticleLink(externalLink);
    QCOMPARE(resolved.size(), 3);
    QCOMPARE(resolved.constLast().at(0).toUrl(), externalLink);
    QVERIFY(resolved.constLast().at(1).toMap().isEmpty());

    const auto catalogPath = directory.filePath(QStringLiteral("wiki-index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(catalogPath, MapDownloadFixtures::archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Port_europe_2.obf.zip\" contentSize=\"200\"/>"
        "<region type=\"map\" name=\"Docks_europe_2.obf.zip\" contentSize=\"100\"/>"
        "<wiki type=\"wikimap\" name=\"Port_europe_2.wiki.obf.zip\"/>"
        "<wiki type=\"wikimap\" name=\"Docks_europe_2.wiki.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath),
                           QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing-download"))));
    downloads.setRegions({});
    const auto location = guide.results().constFirst().toMap().value(QStringLiteral("location")).toPointF();
    const auto savedDestination = guide.results().constFirst().toMap();
    QCOMPARE(downloads.neededTravelMaps({savedDestination}).value(QStringLiteral("status")).toString(),
             QStringLiteral("regions"));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const int x = point.x, y = point.y;
    downloads.setRegions({{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                              {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    QCOMPARE(downloads.neededTravelMaps({savedDestination}).value(QStringLiteral("status")).toString(),
             QStringLiteral("catalog"));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto needed = [&] { return downloads.neededTravelMaps({savedDestination, savedDestination})
                                     .value(QStringLiteral("items")).toList(); };
    QCOMPARE(needed().size(), 2);
    auto unknownDestination = savedDestination;
    unknownDestination.insert(QStringLiteral("location"), QPointF(0, 0));
    const auto partial = downloads.neededTravelMaps({savedDestination, unknownDestination});
    QCOMPARE(partial.value(QStringLiteral("status")).toString(), QStringLiteral("partial"));
    QCOMPARE(partial.value(QStringLiteral("unresolved")).toInt(), 1);
    QCOMPARE(partial.value(QStringLiteral("items")).toList().size(), 2);
    const auto unmatched = downloads.neededTravelMaps({unknownDestination});
    QCOMPARE(unmatched.value(QStringLiteral("status")).toString(), QStringLiteral("partial"));
    QCOMPARE(unmatched.value(QStringLiteral("unresolved")).toInt(), 1);
    QVERIFY(unmatched.value(QStringLiteral("items")).toList().isEmpty());
    // Two distinct destinations in separate regions must each contribute both
    // resource types; an unmatched third must not suppress the usable results.
    const auto otherPoint = OsmAnd::Utilities::convertLatLonTo31({0.0, 0.0});
    const int otherX = otherPoint.x, otherY = otherPoint.y;
    downloads.setRegions({{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}},
                          {QStringLiteral("docks"), {}, QStringLiteral("Docks"), QStringLiteral("Docks_europe"),
                           {{{otherX - 1000, otherY - 1000}, {otherX + 1000, otherY - 1000},
                             {otherX + 1000, otherY + 1000}, {otherX - 1000, otherY + 1000}}}}});
    auto outsideDestination = savedDestination;
    outsideDestination.insert(QStringLiteral("location"), QPointF(30, 30));
    const auto multiple = downloads.neededTravelMaps({savedDestination, unknownDestination, outsideDestination});
    QCOMPARE(multiple.value(QStringLiteral("status")).toString(), QStringLiteral("partial"));
    QCOMPARE(multiple.value(QStringLiteral("unresolved")).toInt(), 1);
    QCOMPARE(multiple.value(QStringLiteral("items")).toList().size(), 4);
    downloads.selectStandardMapAt(QPointF(30, 30), QStringLiteral("No such destination"));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.selectWikipediaAt(QPointF(30, 30), QStringLiteral("No such destination"));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.browseStandardMaps();
    QVERIFY(downloads.rowCount() > 0);
    downloads.setRegions({{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    auto invalidDestination = savedDestination;
    invalidDestination.remove(QStringLiteral("location"));
    QCOMPARE(downloads.neededTravelMaps({invalidDestination}).value(QStringLiteral("unresolved")).toInt(), 1);
    const auto installed = directory.filePath(QStringLiteral("Port_europe.obf"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), installed));
    QCOMPARE(needed().size(), 1);
    QVERIFY(needed().constFirst().toMap().value(QStringLiteral("archiveName")).toString().contains(QStringLiteral("wiki")));
    QVERIFY(QFile::remove(installed));
    downloads.setRegions({{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                              {x + 1000, y + 1000}, {x - 1000, y + 1000}}}},
                          {QStringLiteral("docks"), QStringLiteral("port"), QStringLiteral("Docks"),
                           QStringLiteral("Docks_europe"),
                           {{{x - 500, y - 500}, {x + 500, y - 500},
                              {x + 500, y + 500}, {x - 500, y + 500}}}}});
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), installed));
    QCOMPARE(needed().size(), 1);
    QVERIFY(needed().constFirst().toMap().value(QStringLiteral("archiveName")).toString().contains(QStringLiteral("wiki")));
    const auto installedWiki = directory.filePath(QStringLiteral("Port_europe.wiki.obf"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), installedWiki));
    QVERIFY(needed().isEmpty());
    QVERIFY(QFile::remove(installedWiki));
    QVERIFY(QFile::remove(installed));
    downloads.setRegions({{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                              {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.15, 56.92), 12);
    QTRY_VERIFY(map->mapAvailable());
    auto *open = window->findChild<QObject *>(QStringLiteral("travelGuideAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *target = item(name);
        QVERIFY2(target && target->isVisible(), name);
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("travelQuery"));
    waitForLayers(window);
    tap("travelQuery");
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("No such article")));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("Docks")));
    QTRY_VERIFY(!guide.busy() && item("travelResult0"));
    QCOMPARE(guide.results().constFirst().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    tap("travelResult0");
    QTRY_VERIFY(item("travelArticleBody"));
    waitForLayers(window);
    QCOMPARE(item("travelArticleBody")->property("text").toString(),
             QStringLiteral("A compact guide to the historic docks."));
    QVERIFY(item("travelLanguage")->isVisible());
    tap("travelLanguage");
    QTRY_VERIFY(item("travelLanguage")->property("popup").value<QObject *>()
                    ->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(item("travelArticleBody")->property("text").toString(),
                 QStringLiteral("Un guide du quartier historique des docks."));
    tap("saveTravelArticle");
    QTRY_COMPARE(guide.saved().size(), 1);
    auto unavailableSaved = guide.saved().constFirst().toMap();
    unavailableSaved.insert(QStringLiteral("id"), QStringLiteral("unavailable-destination"));
    unavailableSaved.insert(QStringLiteral("location"), QPointF(30, 30));
    auto unavailableTranslations = unavailableSaved.value(QStringLiteral("translations")).toMap();
    for (auto it = unavailableTranslations.begin(); it != unavailableTranslations.end(); ++it) {
        auto translation = it.value().toMap();
        translation.insert(QStringLiteral("title"), QStringLiteral("No such destination"));
        it.value() = translation;
    }
    unavailableSaved.insert(QStringLiteral("translations"), unavailableTranslations);
    unavailableSaved.insert(QStringLiteral("title"), QStringLiteral("No such destination"));
    guide.setSaved(unavailableSaved, true);
    QTRY_COMPARE(guide.saved().size(), 2);
    saveScreenshot(window, QStringLiteral("phone-travel-article.png"));

    tap("downloadTravelArticleMap");
    QTRY_VERIFY(item("offlineMapType") && item("offlineMapType")->isVisible());
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Port_europe.obf"));
    auto *closeDownloads = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(closeDownloads && QMetaObject::invokeMethod(closeDownloads, "trigger"));
    waitForLayers(window);

    tap("downloadTravelArticleWikipedia");
    QTRY_VERIFY(item("offlineMapType") && item("offlineMapType")->isVisible());
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Port_europe.wiki.obf"));
    closeDownloads = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(closeDownloads && QMetaObject::invokeMethod(closeDownloads, "trigger"));
    waitForLayers(window);

    auto *close = window->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("travelNeededMap0") && item("travelNeededMap0")->isVisible());
    QTRY_VERIFY(item("travelNeededMap1") && item("travelNeededMap1")->isVisible());
    QTRY_VERIFY(item("travelResourcesStatus") && item("travelResourcesStatus")->isVisible());
    QVERIFY(item("travelResourcesStatus")->property("text").toString().contains(QStringLiteral("no matching")));
    saveScreenshot(window, QStringLiteral("phone-travel-partial-resources.png"));
    tap("travelSavedTab");
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    tap("travelResult0");
    QTRY_VERIFY(item("downloadTravelArticleMap") && item("downloadTravelArticleMap")->isVisible());
    waitForLayers(window);
    tap("downloadTravelArticleMap");
    QTRY_VERIFY(item("offlineMapsEmpty") && item("offlineMapsEmpty")->isVisible());
    waitForLayers(window);
    QCOMPARE(downloads.rowCount(), 0);
    saveScreenshot(window, QStringLiteral("phone-travel-unmatched-map.png"));
    closeDownloads = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(closeDownloads && QMetaObject::invokeMethod(closeDownloads, "trigger"));
    waitForLayers(window);
    tap("downloadTravelArticleWikipedia");
    QTRY_VERIFY(item("offlineMapsEmpty") && item("offlineMapsEmpty")->isVisible());
    waitForLayers(window);
    QCOMPARE(downloads.rowCount(), 0);
    closeDownloads = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(closeDownloads && QMetaObject::invokeMethod(closeDownloads, "trigger"));
    waitForLayers(window);
    close = window->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    guide.setSaved(unavailableSaved, false);
    tap("travelExploreTab");
    QTRY_VERIFY(item("travelNeededMap0") && item("travelNeededMap0")->isVisible());
    tap("travelNeededMap0");
    QTRY_VERIFY(downloads.activity().isEmpty() && !downloads.error().isEmpty());
    QTRY_VERIFY(item("travelResourcesError") && item("travelResourcesError")->isVisible());
    TravelGuide savedAfterRestart(settings);
    QCOMPARE(savedAfterRestart.saved().size(), 1);
    tap("travelSavedTab");
    QTRY_VERIFY(item("travelResult0"));
    const auto article = guide.saved().constFirst().toMap();
    auto introduction = article;
    introduction.insert(QStringLiteral("id"), QStringLiteral("test:introduction"));
    auto translations = introduction.value(QStringLiteral("translations")).toMap();
    auto english = translations.value(QStringLiteral("en")).toMap();
    english.insert(QStringLiteral("title"), QStringLiteral("Introduction"));
    english.insert(QStringLiteral("sections"), OfflineArticleText::sections(
        QStringLiteral("<h2>History</h2><p>The old docks</p><h2>Visiting</h2><p>The riverside</p>")));
    english.insert(QStringLiteral("links"), QVariantList{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Docks")}, {QStringLiteral("url"), localLink.toString()}},
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Website")}, {QStringLiteral("url"), externalLink.toString()}},
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Wikipedia")}, {QStringLiteral("url"),
            QStringLiteral("https://en.m.wikipedia.org/wiki/Monte_Carlo#History")}},
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Map")}, {QStringLiteral("url"),
            QStringLiteral("geo:56.93,24.16?z=14&m=The+Docks")}}
    });
    translations.insert(QStringLiteral("en"), english);
    introduction.insert(QStringLiteral("translations"), translations);
    introduction.insert(QStringLiteral("title"), QStringLiteral("Introduction"));
    guide.setSaved(introduction, true);
    QTRY_VERIFY(item("travelResult1"));
    tap("travelResult0");
    QTRY_VERIFY(item("travelArticleLink0"));
    waitForLayers(window);
    tap("travelArticleLink0");
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    waitForLayers(window);
    auto *linkedArticle = layers->property("currentItem").value<QObject *>();
 QVERIFY(linkedArticle);
 QCOMPARE(linkedArticle->property("title").toString(), QStringLiteral("Docks"));
 auto linkedData = linkedArticle->property("article").toMap();
 auto linkedTranslations = linkedData.value(QStringLiteral("translations")).toMap();
 auto linkedEnglish = linkedTranslations.value(QStringLiteral("en")).toMap();
 linkedEnglish.insert(QStringLiteral("links"), QVariantList{
     QVariantMap{{QStringLiteral("text"), QStringLiteral("Map")},
                 {QStringLiteral("url"), QStringLiteral("geo:56.93,24.16?z=14&m=The+Docks")}}});
 linkedTranslations.insert(QStringLiteral("en"), linkedEnglish);
 linkedData.insert(QStringLiteral("translations"), linkedTranslations);
 QVERIFY(linkedArticle->setProperty("article", linkedData));
 waitForLayers(window);
 auto *linkedLink = sceneItem(qobject_cast<QQuickItem *>(linkedArticle), QStringLiteral("travelArticleLink0"));
 QTRY_VERIFY(linkedLink && linkedLink->isVisible());
 revealControl(linkedLink);
 const auto linkedPoint = sceneCenter(linkedLink);
 QTest::touchEvent(window, touch).press(0, linkedPoint, window);
 QTest::touchEvent(window, touch).release(0, linkedPoint, window);
 QTRY_COMPARE(layers->property("depth").toInt(), 1);
 QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
 waitForLayers(window);
 tap("returnToTravelArticle");
 QTRY_COMPARE(layers->property("depth").toInt(), 4);
 waitForLayers(window);
 linkedArticle = layers->property("currentItem").value<QObject *>();
 QCOMPARE(linkedArticle->property("title").toString(), QStringLiteral("Docks"));
 QVERIFY(QMetaObject::invokeMethod(linkedArticle, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    waitForLayers(window);
    auto *currentArticle = qobject_cast<QQuickItem *>(layers->property("currentItem").value<QObject *>());
    QVERIFY(currentArticle);
    QCOMPARE(currentArticle->property("title").toString(), QStringLiteral("Introduction"));
    tap("travelArticleContents");
    const auto outline = currentArticle->findChild<QObject *>(QStringLiteral("travelArticleOutline"));
    QTRY_VERIFY(outline && outline->property("opened").toBool());
    QTRY_VERIFY(item("travelArticleHeading1") && item("travelArticleHeading1")->isVisible());
    tap("travelArticleHeading1");
    QTRY_VERIFY(!outline->property("visible").toBool());
    const auto website = [&] { return sceneItem(currentArticle, QStringLiteral("travelArticleLink1")); };
    QTRY_VERIFY(website() && website()->isVisible());
    const auto websitePoint = sceneCenter(website());
    QTest::touchEvent(window, touch).press(0, websitePoint, window);
    QTest::touchEvent(window, touch).release(0, websitePoint, window);
    const auto external = currentArticle->findChild<QObject *>(QStringLiteral("travelExternalLink"));
    QTRY_VERIFY(external && external->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!external->property("visible").toBool());
    tap("travelArticleLink2");
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    waitForLayers(window);
    auto *wikiPage = layers->property("currentItem").value<QObject *>();
    QVERIFY(wikiPage);
    QCOMPARE(wikiPage->objectName(), QStringLiteral("wikiArticlePage"));
    QCOMPARE(wikiPage->property("placeName").toString(), QStringLiteral("Monte Carlo"));
 QCOMPARE(wikiPage->property("travelContext").toMap().value(QStringLiteral("articles")).toList()
              .constLast().toMap().value(QStringLiteral("language")).toString(), QStringLiteral("en"));
    QTRY_VERIFY(!wikiPage->property("loading").toBool());
    QVERIFY(QMetaObject::invokeMethod(wikiPage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    waitForLayers(window);
    tap("travelArticleLink3");
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.16, 56.93)).length() < 1e-5);
    QTRY_COMPARE(map->zoom(), 14.0f);
    QTRY_VERIFY(item("placeName") && item("placeName")->isVisible());
    QCOMPARE(item("placeName")->property("text").toString(), QStringLiteral("The Docks"));
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    tap("returnToTravelArticle");
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    waitForLayers(window);
    QCOMPARE(layers->property("currentItem").value<QObject *>()->property("title").toString(),
             QStringLiteral("Introduction"));
    auto *returned = layers->property("currentItem").value<QObject *>();
    QVERIFY(QMetaObject::invokeMethod(returned, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
 auto *returnGuide = layers->property("currentItem").value<QObject *>();
 QCOMPARE(returnGuide->property("selectedTab").toInt(), 1);
 QCOMPARE(returnGuide->property("searchText").toString(), QStringLiteral("Docks"));
    QVERIFY(QMetaObject::invokeMethod(returnGuide, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    tap("travelSavedTab");
    guide.setSaved(introduction, false);
    guide.removeBook(guide.books().constFirst());
    QCOMPARE(guide.saved().size(), 1);
    QTRY_VERIFY(item("removeSavedTravelArticle0") && item("removeSavedTravelArticle0")->isVisible());
    tap("removeSavedTravelArticle0");
    QTRY_VERIFY(guide.saved().isEmpty());
    const auto findUndo = [](QQuickItem *parent, const auto &self) -> QQuickItem * {
        if (parent->isVisible() && parent->property("text").toString() == QStringLiteral("Undo"))
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *found = self(child, self))
                return found;
        }
        return nullptr;
    };
    QQuickItem *undo = nullptr;
    QTRY_VERIFY((undo = findUndo(window->contentItem(), findUndo)));
    QVERIFY(!window->grabWindow().isNull());
    const auto undoPosition = sceneCenter(undo);
    QTest::touchEvent(window, touch).press(0, undoPosition, window);
    QTest::touchEvent(window, touch).release(0, undoPosition, window);
    QTRY_COMPARE(guide.saved().size(), 1);
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    tap("travelResult0");
    QTRY_VERIFY(item("travelArticleBody") && item("travelArticleBody")->isVisible());
    waitForLayers(window);
    tap("saveTravelArticle");
    QTRY_VERIFY(guide.saved().isEmpty());
}

void MapViewTest::showsTravelArticleTrackWithTouch()
{
    const QLocale previousLocale;
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto fixtureDirectory = QFileInfo(QStringLiteral(OSMLIN_TRAVEL_FIXTURE)).absolutePath();
    const auto copiedBook = directory.filePath(QStringLiteral("docks-route.travel.obf"));
    QVERIFY(QFile::copy(fixtureDirectory + QStringLiteral("/docks-route.travel.obf"), copiedBook));
    const auto book = QUrl::fromLocalFile(copiedBook);
    QVERIFY2(guide.addBook(book), qPrintable(guide.error()));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *open = window->findChild<QObject *>(QStringLiteral("travelGuideAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("travelQuery"));
    waitForLayers(window);
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("Docks")));
    QTRY_VERIFY(!guide.busy() && item("travelResult0") && item("travelResult0")->isVisible());
    QCOMPARE(guide.results().constFirst().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    tap(item("travelResult0"));
    QTRY_VERIFY(item("showTravelArticleTrack") && item("showTravelArticleTrack")->isVisible());
    waitForLayers(window);
    tap(item("showTravelArticleTrack"));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QCOMPARE(tracks.waypoints(0).size(), 1);
    QVERIFY(tracks.bounds(0).isValid());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0))));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-travel-track.png"));

    const auto article = guide.results().constFirst().toMap();
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.15, 56.92), 12);
    QTRY_VERIFY(!map->mapsLoading() && !map->mapName().isEmpty());
    QTRY_VERIFY(item("showTrackOnMap") && item("showTrackOnMap")->isEnabled());
    revealControl(item("showTrackOnMap"));
    tap(item("showTrackOnMap"));
    QTRY_VERIFY(tracks.isShown(0));
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    waitForLayers(window);
    tap(item("returnToTravelArticle"));
    QTRY_VERIFY(item("showTravelArticleTrack") && item("showTravelArticleTrack")->isVisible());
    waitForLayers(window);
    auto missing = article;
    missing.insert(QStringLiteral("id"), QStringLiteral("missing-route"));
    missing.insert(QStringLiteral("route_id"), QStringLiteral("missing-route"));
    missing.insert(QStringLiteral("ref"), QStringLiteral("missing-route"));
    QSignalSpy loaded(&guide, &TravelGuide::articleTrackLoaded);
    QVERIFY(guide.loadArticleTrack(missing, QStringLiteral("en")));
    QTRY_COMPARE(loaded.size(), 1);
    QCOMPARE(loaded.constFirst().at(2).toBool(), false);
    QCOMPARE(guide.saveArticleTrack(&tracks, QStringLiteral("Missing")), -1);
    QCOMPARE(tracks.rowCount(), 1);
    guide.setSaved(article, true);
    // Removing the book immediately must not race the asynchronous snapshot.
    guide.removeBook(guide.books().constFirst());
    QVERIFY(!guide.saved().constFirst().toMap().value(QStringLiteral("savedTracks")).toMap()
                 .value(QStringLiteral("en")).toByteArray().isEmpty());
    QVERIFY(QFile::remove(copiedBook));
    settings.sync();
    QSettings restartedSettings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide restarted(restartedSettings);
    QVERIFY(restarted.books().isEmpty());
    QCOMPARE(restarted.saved().size(), 1);
    QSignalSpy offlineLoaded(&restarted, &TravelGuide::articleTrackLoaded);
    QVERIFY(restarted.loadArticleTrack(restarted.saved().constFirst().toMap(), QStringLiteral("en")));
    QTRY_COMPARE(offlineLoaded.size(), 1);
    QVERIFY(offlineLoaded.constFirst().at(2).toBool());
    const auto position = tracks.waypoints(0).constFirst().location;
    const auto matchedWaypoint = restarted.articleTrackWaypoint(position);
    QCOMPARE(matchedWaypoint.value(QStringLiteral("location")).toPointF(), position);
    QCOMPARE(matchedWaypoint.value(QStringLiteral("label")).toString(), tracks.waypoints(0).constFirst().name);
    QVERIFY(restarted.articleTrackWaypoint(position + QPointF(0.01, 0.01)).isEmpty());
    QCOMPARE(restarted.saveArticleTrack(&tracks, QStringLiteral("Offline Docks")), 1);
    QVERIFY(restarted.articleTrackWaypoint(position).isEmpty());
    QCOMPARE(tracks.waypoints(1).size(), 1);
    QVERIFY(tracks.bounds(1).isValid());
    // Closing immediately after saving must also complete the pending snapshot.
    const auto shutdownPath = directory.filePath(QStringLiteral("shutdown.ini"));
    QVERIFY(QFile::copy(fixtureDirectory + QStringLiteral("/docks-route.travel.obf"), copiedBook));
    {
        QSettings shutdownSettings(shutdownPath, QSettings::IniFormat);
        TravelGuide shuttingDown(shutdownSettings);
        QVERIFY(shuttingDown.addBook(book));
        shuttingDown.setSaved(article, true);
    }
    QVERIFY(QFile::remove(copiedBook));
    {
        QSettings shutdownSettings(shutdownPath, QSettings::IniFormat);
        TravelGuide afterShutdown(shutdownSettings);
        QVERIFY(afterShutdown.books().isEmpty());
        QCOMPARE(afterShutdown.saved().size(), 1);
        QSignalSpy shutdownLoaded(&afterShutdown, &TravelGuide::articleTrackLoaded);
        QVERIFY(afterShutdown.loadArticleTrack(afterShutdown.saved().constFirst().toMap(), QStringLiteral("en")));
        QTRY_COMPARE(shutdownLoaded.size(), 1);
        QVERIFY(shutdownLoaded.constFirst().at(2).toBool());
    }
    tap(item("showTravelArticleTrack"));
    QTRY_COMPARE(tracks.rowCount(), 3);
}
