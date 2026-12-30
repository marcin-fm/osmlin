#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "articles/TravelGuide.h"
#include "tracks/Tracks.h"
#include "articles/OfflineArticleText.h"
#include "ArticleImageServer.h"

#include <QFile>
#include <QBuffer>
#include <QImage>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkReply>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace
{
const QByteArray articleImagePng = QByteArray::fromBase64(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/lXcAAAAASUVORK5CYII=");

bool hasImageReply(const TravelGuide &guide, const QString &source)
{
    for (const auto *reply : guide.findChildren<QNetworkReply *>()) {
        if (reply->url() == QUrl(source))
            return true;
    }
    return false;
}
}

void MapViewTest::cachesArticleImagesWithPolicy()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    bool wifi = false;
    guide.setImageWifiProvider([&wifi] { return wifi; });
    ArticleImageServer server(articleImagePng);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto origin = server.origin();
    const auto url = server.imageUrl();
    // get() creates the reply before returning, even before the server sees traffic.
    QCOMPARE(guide.imageDownloadPolicy(), 2);
    wifi = true;
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(guide.cachedArticleImage(QStringLiteral("data:image/svg+xml;base64,PHN2Zy8+")).isEmpty());
    QVERIFY(!hasImageReply(guide, url));
    QCOMPARE(server.requestCount(), 0);
    guide.setImageFixtureOrigin(origin);
    wifi = false;
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(!hasImageReply(guide, url));
    QCOMPARE(server.requestCount(), 0);
    wifi = true;
    QSignalSpy finished(&guide, &TravelGuide::articleImageChanged);
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(hasImageReply(guide, url));
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(server.requestCount(), 1);
    QVERIFY(guide.cachedArticleImage(url).isLocalFile());
    guide.setImageDownloadPolicy(0);
    wifi = false;
    QVERIFY(guide.cachedArticleImage(url).isLocalFile());
    const auto uncached = url + QStringLiteral("?new");
    QVERIFY(guide.cachedArticleImage(uncached).isEmpty());
    QVERIFY(!hasImageReply(guide, uncached));
    QCOMPARE(server.requestCount(), 1);
    TravelGuide reopened(settings);
    reopened.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    reopened.setImageFixtureOrigin(origin);
    QCOMPARE(reopened.imageDownloadPolicy(), 0);
    QVERIFY(reopened.cachedArticleImage(url).isLocalFile());
    QVERIFY(reopened.cachedArticleImage(QStringLiteral("file:///etc/passwd")).isEmpty());
}

void MapViewTest::retriesArticleImageAfterHttpError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    ArticleImageServer server(articleImagePng, true);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto url = server.imageUrl();
    guide.setImageFixtureOrigin(server.origin());
    guide.setImageDownloadPolicy(1);
    QSignalSpy finished(&guide, &TravelGuide::articleImageChanged);

    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(hasImageReply(guide, url));
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(finished.constFirst().constFirst().toString(), url);
    QCOMPARE(server.requestCount(), 1);
    QTRY_VERIFY(!hasImageReply(guide, url));
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(!hasImageReply(guide, url));
    QCOMPARE(server.requestCount(), 1);

    guide.setImageDownloadPolicy(0);
    guide.setImageDownloadPolicy(1);
    QVERIFY(guide.cachedArticleImage(url).isEmpty());
    QVERIFY(hasImageReply(guide, url));
    QTRY_COMPARE(finished.size(), 2);
    QCOMPARE(finished.constLast().constFirst().toString(), url);
    QCOMPARE(server.requestCount(), 2);
    QTRY_VERIFY(!hasImageReply(guide, url));
    QVERIFY(guide.cachedArticleImage(url).isLocalFile());
}

static auto articleItemLookup(QQuickWindow *window)
{
    return [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
}

static void verifyTravelTranslations(const QVariantMap &article, const QPointF &location)
{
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
}

static void buildMultilingualArticle(QVariantMap &article)
{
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
    article = TravelGuide::fromTags(tags, {{QStringLiteral("fr"), QStringLiteral("Les Docks")}},
                                               QStringLiteral("Docks"), QStringLiteral("fr"), location);
    QCOMPARE(article.value(QStringLiteral("id")).toString(), QStringLiteral("Q42"));
    verifyTravelTranslations(article, location);
    if (QTest::currentTestFailed())
        return;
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
}

void MapViewTest::storesOfflineTravelArticles()
{
    QVariantMap article;
    buildMultilingualArticle(article);
    if (QTest::currentTestFailed())
        return;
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
        QCOMPARE(resolved.size(), 1);
        QCOMPARE(resolved.takeFirst().at(1).toMap(), QVariantMap{});
        guide.resolveArticleLink(QUrl(QStringLiteral("https://example.test/wiki/Les_Docks")));
        QCOMPARE(resolved.size(), 1);
        QCOMPARE(resolved.takeFirst().at(1).toMap(), QVariantMap{});
        guide.setSaved(article, false);
        QVERIFY(guide.saved().isEmpty());
    }
    QSettings settings(path, QSettings::IniFormat);
    TravelGuide guide(settings);
    QVERIFY(guide.saved().isEmpty());
    QVERIFY(guide.cachedArticleImage(QStringLiteral("https://example.test/remote.png")).isEmpty());
}

namespace {
void checkTravelRegions(MapDownloads &downloads, const QVariantMap &savedDestination,
                        const MapDownloads::Region &port)
{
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
    downloads.setRegions({port,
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
    downloads.setRegions({port});
    auto invalidDestination = savedDestination;
    invalidDestination.remove(QStringLiteral("location"));
    QCOMPARE(downloads.neededTravelMaps({invalidDestination}).value(QStringLiteral("unresolved")).toInt(), 1);
}

void prepareTravelResources(MapDownloads &downloads, const QVariantMap &savedDestination,
                            const QTemporaryDir &directory)
{
    downloads.setRegions({});
    const auto location = savedDestination.value(QStringLiteral("location")).toPointF();
    QCOMPARE(downloads.neededTravelMaps({savedDestination}).value(QStringLiteral("status")).toString(),
             QStringLiteral("regions"));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const int x = point.x, y = point.y;
    const MapDownloads::Region port{QStringLiteral("port"), {}, QStringLiteral("Port"), QStringLiteral("Port_europe"),
                                    {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                                      {x + 1000, y + 1000}, {x - 1000, y + 1000}}}};
    downloads.setRegions({port});
    QCOMPARE(downloads.neededTravelMaps({savedDestination}).value(QStringLiteral("status")).toString(),
             QStringLiteral("catalog"));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto needed = [&] { return downloads.neededTravelMaps({savedDestination, savedDestination})
                                     .value(QStringLiteral("items")).toList(); };
    QCOMPARE(needed().size(), 2);
    checkTravelRegions(downloads, savedDestination, port);
    if (QTest::currentTestFailed())
        return;
    const auto installed = directory.filePath(QStringLiteral("Port_europe.obf"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), installed));
    QCOMPARE(needed().size(), 1);
    QVERIFY(needed().constFirst().toMap().value(QStringLiteral("archiveName")).toString().contains(QStringLiteral("wiki")));
    QVERIFY(QFile::remove(installed));
    downloads.setRegions({port,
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
    downloads.setRegions({port});
}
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
    prepareTravelResources(downloads, guide.results().constFirst().toMap(), directory);
    if (QTest::currentTestFailed())
        return;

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
    const auto item = articleItemLookup(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    const auto currentPageAfterTransition = [&]() -> QObject * {
        if (!layersReady(window))
            return nullptr;
        return layers->property("currentItem").value<QObject *>();
    };
    QTRY_VERIFY(item("travelQuery"));
    QVERIFY(currentPageAfterTransition());
    QVERIFY(tap("travelQuery"));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("z")));
    QTRY_VERIFY(!guide.busy() && item("travelEmptyResults")->isVisible());
    QCOMPARE(item("travelEmptyResults")->property("text").toString(), QStringLiteral("Enter at least two characters"));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("zz")));
    QTRY_VERIFY(!guide.busy() && item("travelEmptyResults")->isVisible());
    QCOMPARE(item("travelEmptyResults")->property("text").toString(), QStringLiteral("No matching articles"));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("No such article")));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("Docks")));
    QTRY_VERIFY(!guide.busy() && item("travelResult0"));
    QCOMPARE(guide.results().constFirst().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    QVERIFY(tap("travelResult0"));
    QTRY_VERIFY(item("travelArticleBody"));
    QVERIFY(currentPageAfterTransition());
    QCOMPARE(item("travelArticleBody")->property("text").toString(),
             QStringLiteral("A compact guide to the historic docks."));
    auto *language = item("travelLanguage");
    QVERIFY(language && language->isVisible());
    QVERIFY(tap("travelLanguage"));
    QTRY_VERIFY(item("travelLanguage")
                && item("travelLanguage")->property("popup").value<QObject *>()
                && item("travelLanguage")->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(item("travelArticleBody")->property("text").toString(),
                 QStringLiteral("Un guide du quartier historique des docks."));
    QVERIFY(tap("saveTravelArticle"));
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

    const auto closeDownloads = [layers, &currentPageAfterTransition] {
        auto *page = currentPageAfterTransition();
        if (!page)
            return false;
        auto *action = page->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
        if (!action || !QMetaObject::invokeMethod(action, "trigger"))
            return false;
        auto *returned = currentPageAfterTransition();
        return returned && layers->property("depth").toInt() == 3
            && returned->objectName() == QStringLiteral("travelArticlePage");
    };
    QVERIFY(tap("downloadTravelArticleMap"));
    QTRY_VERIFY(item("offlineMapType") && item("offlineMapType")->isVisible());
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Port_europe.obf"));
    QVERIFY(closeDownloads());

    QVERIFY(tap("downloadTravelArticleWikipedia"));
    QTRY_VERIFY(item("offlineMapType") && item("offlineMapType")->isVisible());
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Port_europe.wiki.obf"));
    QVERIFY(closeDownloads());

    auto *close = window->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(currentPageAfterTransition());
    QTRY_VERIFY(item("travelNeededMap0") && item("travelNeededMap0")->isVisible());
    QTRY_VERIFY(item("travelNeededMap1") && item("travelNeededMap1")->isVisible());
    QTRY_VERIFY(item("travelResourcesStatus") && item("travelResourcesStatus")->isVisible());
    QVERIFY(item("travelResourcesStatus")->property("text").toString().contains(QStringLiteral("no matching")));
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("z")));
    QTRY_VERIFY(!guide.busy() && item("travelSearchFeedback") && item("travelSearchFeedback")->isVisible());
    QCOMPARE(item("travelSearchFeedback")->property("text").toString(), QStringLiteral("Enter at least two characters"));
    QVERIFY(item("travelResourcesStatus")->isVisible());
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("zz")));
    QTRY_VERIFY(!guide.busy() && item("travelSearchFeedback")->isVisible());
    QCOMPARE(item("travelSearchFeedback")->property("text").toString(), QStringLiteral("No matching articles"));
    QVERIFY(item("travelResourcesStatus")->isVisible());
    QVERIFY(item("travelQuery")->setProperty("text", QStringLiteral("Docks")));
    QTRY_VERIFY(!guide.busy() && !item("travelSearchFeedback")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-travel-partial-resources.png"));
    QVERIFY(tap("travelSavedTab"));
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    QVERIFY(tap("travelResult0"));
    QTRY_VERIFY(item("downloadTravelArticleMap") && item("downloadTravelArticleMap")->isVisible());
    QVERIFY(currentPageAfterTransition());
    QVERIFY(tap("downloadTravelArticleMap"));
    QTRY_VERIFY(item("offlineMapsEmpty") && item("offlineMapsEmpty")->isVisible());
    QVERIFY(currentPageAfterTransition());
    QCOMPARE(downloads.rowCount(), 0);
    saveScreenshot(window, QStringLiteral("phone-travel-unmatched-map.png"));
    QVERIFY(closeDownloads());
    QVERIFY(tap("downloadTravelArticleWikipedia"));
    QTRY_VERIFY(item("offlineMapsEmpty") && item("offlineMapsEmpty")->isVisible());
    QVERIFY(currentPageAfterTransition());
    QCOMPARE(downloads.rowCount(), 0);
    QVERIFY(closeDownloads());
    close = window->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(currentPageAfterTransition());
    guide.setSaved(unavailableSaved, false);
    QVERIFY(tap("travelExploreTab"));
    QTRY_VERIFY(item("travelNeededMap0") && item("travelNeededMap0")->isVisible());
    QVERIFY(tap("travelNeededMap0"));
    QTRY_VERIFY(downloads.activity().isEmpty() && !downloads.error().isEmpty());
    QTRY_VERIFY(item("travelResourcesError") && item("travelResourcesError")->isVisible());
    TravelGuide savedAfterRestart(settings);
    QCOMPARE(savedAfterRestart.saved().size(), 1);
    QVERIFY(tap("travelSavedTab"));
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
    QVERIFY(tap("travelResult0"));
    QTRY_VERIFY(item("travelArticleLink0"));
    QVERIFY(currentPageAfterTransition());
    QVERIFY(tap("travelArticleLink0"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    auto *linkedArticle = currentPageAfterTransition();
    QVERIFY(linkedArticle);
    QCOMPARE(linkedArticle->property("title").toString(), QStringLiteral("Docks"));
    auto *linkedBack = linkedArticle->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(linkedBack);
    QCOMPARE(linkedBack->property("text").toString(), QStringLiteral("Back to article"));
    auto linkedData = linkedArticle->property("article").toMap();
    auto linkedTranslations = linkedData.value(QStringLiteral("translations")).toMap();
    auto linkedEnglish = linkedTranslations.value(QStringLiteral("en")).toMap();
    linkedEnglish.insert(QStringLiteral("links"), QVariantList{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("Map")},
                    {QStringLiteral("url"), QStringLiteral("geo:56.93,24.16?z=14&m=The+Docks")}}});
    linkedTranslations.insert(QStringLiteral("en"), linkedEnglish);
    linkedData.insert(QStringLiteral("translations"), linkedTranslations);
    QVERIFY(linkedArticle->setProperty("article", linkedData));
    auto *settledArticle = qobject_cast<QQuickItem *>(currentPageAfterTransition());
    QVERIFY(settledArticle);
    QQuickItem *linkedLink = nullptr;
    QTRY_VERIFY((linkedLink = sceneItem(settledArticle, QStringLiteral("travelArticleLink0")))
                && linkedLink->isVisible());
    revealControl(linkedLink);
    const auto linkedPoint = sceneCenter(linkedLink);
    QTest::touchEvent(window, touch).press(0, linkedPoint, window);
    QTest::touchEvent(window, touch).release(0, linkedPoint, window);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QVERIFY(currentPageAfterTransition());
    window->showNormal();
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restoreDirection = qScopeGuard([&] { QGuiApplication::setLayoutDirection(previousDirection); });
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
      QGuiApplication::setLayoutDirection(direction);
      for (const QSize size : {QSize(320, 530), QSize(360, 580)}) {
        window->resize(size);
        QTRY_COMPARE(window->size(), size);
        QTest::qWait(1000);
        QTRY_VERIFY(item("compactAction-searchAction") && item("compactAction-searchAction")->isVisible());
        auto *searchButton = item("compactAction-searchAction");
        auto *returnButton = item("returnToTravelArticle");
        QVERIFY(returnButton && returnButton->isVisible());
        const auto originalText = returnButton->property("text");
        for (const auto &label : {originalText.toString(), QStringLiteral("Return to Wikipedia article"),
                                  QStringLiteral("Return to an exceptionally long translated Wikipedia article")}) {
            QVERIFY(returnButton->setProperty("text", label));
            QTest::qWait(100);
            const QRectF returnRect(returnButton->mapToScene(QPointF()), returnButton->size());
            for (auto *other : {searchButton, item("mapCompass"), item("mapStatusMessage")}) {
                if (other && other->isVisible()) {
                    const QRectF otherRect(other->mapToScene(QPointF()), other->size());
                    QVERIFY(!otherRect.intersects(returnRect));
                }
            }
        }
        QVERIFY(returnButton->setProperty("text", originalText));
      }
    }
    QGuiApplication::setLayoutDirection(previousDirection);
    window->showFullScreen();
    QVERIFY(tap("returnToTravelArticle"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    linkedArticle = currentPageAfterTransition();
    QVERIFY(linkedArticle);
    QCOMPARE(linkedArticle->property("title").toString(), QStringLiteral("Docks"));
    linkedBack = linkedArticle->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(linkedBack);
    QCOMPARE(linkedBack->property("text").toString(), QStringLiteral("Back to article"));
    QVERIFY(QMetaObject::invokeMethod(linkedBack, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    auto *currentArticle = qobject_cast<QQuickItem *>(currentPageAfterTransition());
    QVERIFY(currentArticle);
    QCOMPARE(currentArticle->property("title").toString(), QStringLiteral("Introduction"));
    const auto *parentBack = currentArticle->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(parentBack);
    QCOMPARE(parentBack->property("text").toString(), QStringLiteral("Back to travel guides"));
    QVERIFY(tap("travelArticleContents"));
    const auto outline = currentArticle->findChild<QObject *>(QStringLiteral("travelArticleOutline"));
    QTRY_VERIFY(outline && outline->property("opened").toBool());
    QTRY_VERIFY(item("travelArticleHeading1") && item("travelArticleHeading1")->isVisible());
    QVERIFY(tap("travelArticleHeading1"));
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
    QVERIFY(tap("travelArticleLink2"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    auto *wikiPage = currentPageAfterTransition();
    QVERIFY(wikiPage);
    QCOMPARE(wikiPage->objectName(), QStringLiteral("wikiArticlePage"));
    QCOMPARE(wikiPage->property("placeName").toString(), QStringLiteral("Monte Carlo"));
    QCOMPARE(wikiPage->property("travelContext").toMap().value(QStringLiteral("articles")).toList()
                 .constLast().toMap().value(QStringLiteral("language")).toString(), QStringLiteral("en"));
    QTRY_VERIFY(!wikiPage->property("loading").toBool());
    QVERIFY(QMetaObject::invokeMethod(wikiPage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(currentPageAfterTransition());
    QVERIFY(tap("travelArticleLink2"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    auto *linkedWiki = currentPageAfterTransition();
    QVERIFY(linkedWiki);
    QCOMPARE(linkedWiki->objectName(), QStringLiteral("wikiArticlePage"));
    QTRY_VERIFY(!linkedWiki->property("loading").toBool());
    const QVariantMap geoLink{{QStringLiteral("text"), QStringLiteral("Show location")},
                              {QStringLiteral("url"), QStringLiteral("geo:56.95,24.18?z=15&m=Wikipedia+location")}};
    const QVariantMap wikiEnglish{{QStringLiteral("title"), QStringLiteral("Monte Carlo")},
                                  {QStringLiteral("links"), QVariantList{geoLink}}};
    const QVariantMap wikiContent{{QStringLiteral("en"), wikiEnglish}};
    QVERIFY(QMetaObject::invokeMethod(linkedWiki, "showArticle", Q_ARG(QString, QStringLiteral("en")),
                                      Q_ARG(QVariant, QVariant(wikiContent))));
    QTRY_VERIFY(item("wikiArticleLink0") && item("wikiArticleLink0")->isVisible()
                && item("wikiArticleLink0")->isEnabled());
    QVERIFY(tap("wikiArticleLink0"));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.18, 56.95)).length() < 1e-5);
    QTRY_COMPARE(map->zoom(), 15.0f);
    QTRY_VERIFY(item("placeName") && item("placeName")->isVisible());
    QCOMPARE(item("placeName")->property("text").toString(), QStringLiteral("Wikipedia location"));
    QVERIFY(currentPageAfterTransition());
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QCOMPARE(item("returnToTravelArticle")->property("text").toString(),
             QStringLiteral("Return to Wikipedia article"));
    QVERIFY(tap("returnToTravelArticle"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *returnedWiki = currentPageAfterTransition();
    QVERIFY(returnedWiki);
    QCOMPARE(returnedWiki->objectName(), QStringLiteral("wikiArticlePage"));
    QCOMPARE(returnedWiki->property("placeName").toString(), QStringLiteral("Monte Carlo"));
    QCOMPARE(returnedWiki->property("translations").toMap(), wikiContent);
    QCOMPARE(returnedWiki->property("language").toString(), QStringLiteral("en"));
    QVERIFY(!returnedWiki->property("loading").toBool());
    QVERIFY(QMetaObject::invokeMethod(returnedWiki, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    auto *restoredArticle = currentPageAfterTransition();
    QVERIFY(restoredArticle);
    QCOMPARE(restoredArticle->property("title").toString(), QStringLiteral("Introduction"));
    QVERIFY(tap("travelArticleLink3"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(currentPageAfterTransition());
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.16, 56.93)).length() < 1e-5);
    QTRY_COMPARE(map->zoom(), 14.0f);
    QTRY_VERIFY(item("placeName") && item("placeName")->isVisible());
    QCOMPARE(item("placeName")->property("text").toString(), QStringLiteral("The Docks"));
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QVERIFY(tap("returnToTravelArticle"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    auto *returned = currentPageAfterTransition();
    QVERIFY(returned);
    QCOMPARE(returned->property("title").toString(), QStringLiteral("Introduction"));
    QVERIFY(QMetaObject::invokeMethod(returned, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *returnGuide = currentPageAfterTransition();
    QVERIFY(returnGuide);
    QCOMPARE(returnGuide->property("selectedTab").toInt(), 1);
    QCOMPARE(returnGuide->property("searchText").toString(), QStringLiteral("Docks"));
    QVERIFY(QMetaObject::invokeMethod(returnGuide, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *guides = currentPageAfterTransition();
    QVERIFY(guides);
    QVERIFY(guides->setProperty("compactLayout", true));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("travelSavedTab"));
    QTRY_COMPARE(guides->property("selectedTab").toInt(), 1);
    guide.setSaved(introduction, false);
    guide.removeBook(guide.books().constFirst());
    QCOMPARE(guide.saved().size(), 1);
    QTRY_VERIFY(item("removeSavedTravelArticle0") && item("removeSavedTravelArticle0")->isVisible());
    QVERIFY(tap("removeSavedTravelArticle0"));
    QTRY_VERIFY(guide.saved().isEmpty());
    const auto emptyMessage = [window] { return visibleItemWithText(window, QStringLiteral("No saved articles")); };
    QTRY_VERIFY(emptyMessage() && emptyMessage()->width() > 0 && emptyMessage()->height() > 0
                && window->contentItem()->contains(sceneCenter(emptyMessage())));
    QVERIFY(!visibleItemWithText(window, QStringLiteral("No travel books")));
    QVERIFY(!visibleItemWithText(window, QStringLiteral("Open travel books…")));
    const auto undo = [window] { return visibleItemWithText(window, QStringLiteral("Undo")); };
    QTRY_VERIFY(undo());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, undo()));
    QTRY_COMPARE(guide.saved().size(), 1);
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    QVERIFY(!emptyMessage());
    QVERIFY(tap("travelResult0"));
    QTRY_VERIFY(item("travelArticleBody") && item("travelArticleBody")->isVisible());
    QVERIFY(currentPageAfterTransition());
    QVERIFY(tap("saveTravelArticle"));
    QTRY_VERIFY(guide.saved().isEmpty());
}

static void verifyOfflineDocksTrack(TravelGuide &restarted, Tracks &tracks)
{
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
}

void MapViewTest::retainsLinkedArticlePosition()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    QImage fixtureImage(320, 220, QImage::Format_RGB32);
    fixtureImage.fill(Qt::blue);
    QByteArray imageBytes;
    QBuffer imageBuffer(&imageBytes);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
    QVERIFY(fixtureImage.save(&imageBuffer, "PNG"));
    ArticleImageServer server(imageBytes, false, true);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    guide.setImageFixtureOrigin(server.origin());
    guide.setImageDownloadPolicy(1);
    QVariantList sections;
    for (int i = 0; i < 24; ++i)
        sections << QVariantMap{{"heading", QStringLiteral("Room %1").arg(i)}, {"level", 2},
                                {"body", QStringLiteral("A small glass sculpture stands among the paper flowers. ").repeated(4)}};
    const auto article = [](const QString &id, const QString &title, const QVariantList &parts,
                            const QVariantList &links, const QString &imageUrl) {
        const QVariantList images = imageUrl.isEmpty() ? QVariantList()
            : QVariantList{QVariantMap{{"source", imageUrl}, {"alt", "Fixture"}}};
        const QVariantMap translation{{"title", title}, {"parent", QString()}, {"sections", parts}, {"links", links},
                                      {"images", images}, {"imageCount", 1}};
        return QVariantMap{{"id", id}, {"title", title}, {"languages", QStringList{"en"}},
                           {"translations", QVariantMap{{"en", translation}}}, {"location", QPointF()}};
    };
    const QVariantMap link{{"text", QStringLiteral("Garden")},
                           {"url", QStringLiteral("https://en.wikivoyage.org/wiki/Glass_Garden")}};
    guide.setSaved(article(QStringLiteral("destination"), QStringLiteral("Glass Garden"), sections, {}, {}), true);
    guide.setSaved(article(QStringLiteral("source"), QStringLiteral("Pocket Guide"), sections, {link}, server.imageUrl()), true);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)}});
    QVERIFY(window);
    auto *open = window->findChild<QObject *>(QStringLiteral("travelGuideAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = articleItemLookup(window);
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("travelSavedTab") && item("travelSavedTab")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelSavedTab")));
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelResult0")));
    QTRY_VERIFY(item("travelArticleLink0") && item("travelArticleLink0")->isVisible());
    QTRY_COMPARE(server.requestCount(), 1);
    QVERIFY(layersReady(window));
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    auto *source = layers->property("currentItem").value<QObject *>();
    auto *scroll = source->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    for (int attempt = 0; attempt < 2; ++attempt) {
        revealControl(item("travelArticleLink0"));
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(300);
        const qreal position = scroll->property("contentY").toReal();
        QVERIFY(position > 0);
        auto *lastSection = sceneItem(qobject_cast<QQuickItem *>(source), QStringLiteral("travelArticleSection23"));
        QVERIFY(lastSection);
        const qreal sectionOffset = lastSection->mapToScene(QPointF()).y()
            - qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y();
        QVERIFY(CheckedTouch::tapControl(window, touch, item("travelArticleLink0")));
        QTRY_COMPARE(layers->property("depth").toInt(), 4);
        QVERIFY(layersReady(window));
        auto *destination = layers->property("currentItem").value<QObject *>();
        if (attempt == 1) {
            window->resize(390, 960);
            QTRY_COMPARE(window->height(), 960);
        }
        auto *back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
        QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
        QTRY_COMPARE(layers->property("depth").toInt(), 3);
        QVERIFY(layersReady(window));
        QCOMPARE(layers->property("currentItem").value<QObject *>(), source);
        if (attempt == 0) {
            QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - position) < 2);
        } else {
            QTRY_VERIFY(scroll->property("contentY").toReal() <=
                        scroll->property("originY").toReal() + scroll->property("contentHeight").toReal()
                        - scroll->property("height").toReal() + 1);
            const qreal maximum = scroll->property("originY").toReal()
                + scroll->property("contentHeight").toReal() - scroll->property("height").toReal();
            const qreal clampedOffset = sectionOffset + qMax(qreal(0), position - maximum);
            QTRY_VERIFY(qAbs(lastSection->mapToScene(QPointF()).y()
                            - qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()
                            - clampedOffset) < 4);
        }
    }
    window->resize(390, 580);
    QTRY_COMPARE(window->height(), 580);
    auto *mid = sceneItem(qobject_cast<QQuickItem *>(source), QStringLiteral("travelArticleSection10"));
    QVERIFY(mid);
    auto *viewport = qobject_cast<QQuickItem *>(scroll);
    QVERIFY(viewport);
    const qreal midPosition = mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(),
                                            QPointF()).y() + 10;
    QVERIFY(scroll->setProperty("contentY", midPosition));
    QTest::qWait(100);
    const qreal beforeOffset = mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y();
    const auto target = guide.saved().constFirst().toMap();
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target)));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    window->resize(320, 580);
    QTRY_COMPARE(window->width(), 320);
    auto *destination = layers->property("currentItem").value<QObject *>();
    auto *back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(qAbs(mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y() - beforeOffset) < 4);
    QVERIFY(scroll->property("contentY").toReal() > 0);
    server.release();
    auto *image = item("travelArticleImage");
    QVERIFY(image);
    QTRY_COMPARE(image->property("status").toInt(), 1);
    QTest::qWait(300);
    QTRY_VERIFY(qAbs(mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y() - beforeOffset) < 4);

    // A real drag after returning must cancel the pending correction before a later image arrives.
    ArticleImageServer laterServer(imageBytes, false, true);
    QVERIFY(laterServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(laterServer.origin());
    const auto later = article(QStringLiteral("later"), QStringLiteral("Later"), sections, {}, laterServer.imageUrl());
    QVERIFY(source->setProperty("article", later));
    QTRY_COMPARE(laterServer.requestCount(), 1);
    const qreal laterPosition = mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(),
                                               QPointF()).y() + 10;
    QVERIFY(scroll->setProperty("contentY", laterPosition));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target)));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    const QPoint start = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * .7)).toPoint();
    const QPoint end = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * .3)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    const qreal manuallyScrolled = scroll->property("contentY").toReal();
    QVERIFY(qAbs(manuallyScrolled - laterPosition) > 10);
    laterServer.release();
    QTRY_VERIFY(!hasImageReply(guide, laterServer.imageUrl()));
    QTest::qWait(500);
    QVERIFY(qAbs(scroll->property("contentY").toReal() - manuallyScrolled) < 4);

    // Failed media settles the one-shot correction without a later jump.
    ArticleImageServer errorServer(imageBytes, false, true);
    QVERIFY(errorServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(errorServer.origin());
    const auto failing = article(QStringLiteral("failing"), QStringLiteral("Failing"), sections, {}, errorServer.imageUrl());
    QVERIFY(source->setProperty("article", failing));
    QTRY_COMPARE(errorServer.requestCount(), 1);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target)));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    const qreal beforeError = scroll->property("contentY").toReal();
    errorServer.release(true);
    QTRY_VERIFY(!hasImageReply(guide, errorServer.imageUrl()));
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    QTest::qWait(500);
    QVERIFY(qAbs(scroll->property("contentY").toReal() - beforeError) < 4);

    // No image means restoration completes immediately and does not remain armed.
    const auto noImage = article(QStringLiteral("no-image"), QStringLiteral("No image"), sections, {}, {});
    QVERIFY(source->setProperty("article", noImage));
    QTRY_VERIFY(!item("travelArticleImage"));
    QTRY_VERIFY(mid->height() > 0);
    auto contentTop = [&] {
        return mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y();
    };
    qreal previousTop = contentTop();
    int stableSamples = 0;
    for (int attempt = 0; attempt < 40 && stableSamples < 3; ++attempt) {
        QTest::qWait(25);
        const qreal top = contentTop();
        stableSamples = qAbs(top - previousTop) < 0.1 ? stableSamples + 1 : 0;
        previousTop = top;
    }
    QCOMPARE(stableSamples, 3);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    const qreal noImagePosition = scroll->property("contentY").toReal();
    QVERIFY(noImagePosition > 0);
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target)));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - noImagePosition) < 4);
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());

}

void MapViewTest::returnsFromRegularTrackOverview()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("walk.gpx")),
        R"(<gpx version="1.1"><trk><name>Walk</name><trkseg><trkpt lat="0" lon="0"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *open = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = articleItemLookup(window);
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen",
                                      Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Walk"))));
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    auto *back = item("trackOverviewPage")->findChild<QObject *>(QStringLiteral("closeTrackOverviewAction"));
    QVERIFY(back);
    QCOMPARE(back->property("text").toString(), QStringLiteral("Back to tracks"));
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *open = window->findChild<QObject *>(QStringLiteral("travelGuideAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = articleItemLookup(window);
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("travelQuery"));
    QVERIFY(layersReady(window));
    auto *query = item("travelQuery");
    QVERIFY(query && query->setProperty("text", QStringLiteral("Docks")));
    QTRY_VERIFY(!guide.busy() && item("travelResult0") && item("travelResult0")->isVisible());
    QCOMPARE(guide.results().constFirst().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Docks"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelResult0")));
    QTRY_VERIFY(item("showTravelArticleTrack") && item("showTravelArticleTrack")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showTravelArticleTrack")));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QCOMPARE(tracks.waypoints(0).size(), 1);
    QVERIFY(tracks.bounds(0).isValid());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0))));
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-travel-track.png"));

    const auto article = guide.results().constFirst().toMap();
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.15, 56.92), 12);
    QTRY_VERIFY(!map->mapsLoading() && !map->mapName().isEmpty());
    QTRY_VERIFY(item("showTrackOnMap") && item("showTrackOnMap")->isEnabled());
    revealControl(item("showTrackOnMap"));
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showTrackOnMap")));
    QTRY_VERIFY(tracks.isShown(0));
    QTRY_VERIFY(item("returnToTravelArticle") && item("returnToTravelArticle")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("returnToTravelArticle")));
    QTRY_VERIFY(item("showTravelArticleTrack") && item("showTravelArticleTrack")->isVisible());
    QVERIFY(layersReady(window));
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
    verifyOfflineDocksTrack(restarted, tracks);
    if (QTest::currentTestFailed())
        return;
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
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showTravelArticleTrack")));
    QTRY_COMPARE(tracks.rowCount(), 3);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    auto *trackBack = item("trackOverviewPage")->findChild<QObject *>(QStringLiteral("closeTrackOverviewAction"));
    QVERIFY(trackBack);
    QCOMPARE(trackBack->property("text").toString(), QStringLiteral("Back to article"));
    QVERIFY(QMetaObject::invokeMethod(trackBack, "trigger"));
    QTRY_VERIFY(item("showTravelArticleTrack") && item("showTravelArticleTrack")->isVisible());
}
