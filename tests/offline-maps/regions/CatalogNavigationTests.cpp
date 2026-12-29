#include "../MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

void MapDownloadsTest::navigatesCatalogRegions()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Brittany_france_europe_2.obf.zip\"/>"
        "<region type=\"fonts\" name=\"font.otf.zip\"/>"
        "<region type=\"map\" name=\"Unknown_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const QList<MapDownloads::Region> regions{
        {QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
        {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"), QStringLiteral("France_europe"), {},
         QStringLiteral("France region description")},
        {QStringLiteral("brittany"), QStringLiteral("france"), QStringLiteral("Brittany"), QStringLiteral("Brittany_france_europe")},
    };
    downloads.setRegions(regions);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto role = [&](const QByteArray &name) { return downloads.roleNames().key(name); };
    QCOMPARE(downloads.rowCount(), 2);
    QCOMPARE(downloads.data(downloads.index(0), role("mapTitle")).toString(), QStringLiteral("Europe"));
    downloads.enterRegion(QStringLiteral("europe"));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.enterRegion(QStringLiteral("france"));
    QCOMPARE(downloads.rowCount(), 2);
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(downloads.regionDescription(), QStringLiteral("France region description"));
    QVERIFY(downloads.canGoBack());
    const QStringList pathToFrance{QStringLiteral("europe"), QStringLiteral("france")};
    downloads.setCatalogType(static_cast<int>(MapCatalog::Type::Font));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role("fileName")).toString(), QStringLiteral("font.otf"));
    QCOMPARE(downloads.regionTitle(), QString());
    QCOMPARE(downloads.regionDescription(), QString());
    QVERIFY(!downloads.canGoBack());
    downloads.setCatalogType(static_cast<int>(MapCatalog::Type::Standard));
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(downloads.regionDescription(), QStringLiteral("France region description"));
    QVERIFY(downloads.canGoBack());
    downloads.setFilter(QStringLiteral("Brittany"));
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(!downloads.data(downloads.index(0), role("isRegion")).toBool());
    downloads.setFilter({});
    downloads.backRegion();
    QCOMPARE(downloads.regionTitle(), QStringLiteral("Europe"));
    downloads.backRegion();
    QVERIFY(!downloads.canGoBack());
    QSignalSpy regionsChanged(&downloads, &MapDownloads::regionChanged);
    QSignalSpy modelReset(&downloads, &QAbstractItemModel::modelReset);
    QVERIFY(downloads.restoreBrowsePath(pathToFrance));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);
    QVERIFY(!downloads.restoreBrowsePath({QStringLiteral("europe"), QStringLiteral("missing")}));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);
    // Brittany exists, but it belongs under France rather than directly under Europe.
    QVERIFY(!downloads.restoreBrowsePath({QStringLiteral("europe"), QStringLiteral("brittany")}));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);

    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads browser(directory.path(), QUrl::fromLocalFile(path));
        browser.setRegions(regions);
        browser.setSettings(settings);
        browser.openBrowser();
        browser.refresh();
        QTRY_VERIFY(browser.activity().isEmpty());
        browser.enterRegion(QStringLiteral("europe"));
        browser.enterRegion(QStringLiteral("france"));
        QCOMPARE(browser.browsePath(), pathToFrance);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads browser(directory.path(), QUrl::fromLocalFile(path));
        browser.setRegions(regions);
        browser.setSettings(settings);
        browser.openBrowser();
        browser.refresh();
        QTRY_VERIFY(browser.activity().isEmpty());
        QCOMPARE(browser.browsePath(), pathToFrance);
        QCOMPARE(browser.regionTitle(), QStringLiteral("France"));
    }

    downloads.setRegions({});
    QCOMPARE(downloads.rowCount(), 3);
}

void MapDownloadsTest::restoresLongestAvailableBrowsePath()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/browsePath"),
                      QStringList{QStringLiteral("europe"), QStringLiteral("missing")});
    MapDownloads browser(directory.path(), QUrl::fromLocalFile(catalogPath));
    browser.setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                        {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                         QStringLiteral("France_europe")}});
    browser.setSettings(settings);
    browser.openBrowser();
    QCOMPARE(browser.browsePath(), QStringList{});
    QSignalSpy regionsChanged(&browser, &MapDownloads::regionChanged);
    QSignalSpy modelReset(&browser, &QAbstractItemModel::modelReset);
    int restoreResets = 0;
    QStringList restoreEvents;
    connect(&browser, &QAbstractItemModel::modelReset, &browser, [&] {
        if (browser.browsePath() == QStringList{QStringLiteral("europe")}) {
            ++restoreResets;
            restoreEvents.append(QStringLiteral("reset"));
        }
    });
    connect(&browser, &MapDownloads::regionChanged, &browser, [&] {
        restoreEvents.append(QStringLiteral("region"));
    });
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    QCOMPARE(browser.browsePath(), QStringList{QStringLiteral("europe")});
    QCOMPARE(settings.value(QStringLiteral("downloads/browsePath")).toStringList(),
             QStringList{QStringLiteral("europe")});
    QCOMPARE(regionsChanged.size(), 1);
    QVERIFY(modelReset.size() >= 1);
    QCOMPARE(restoreResets, 1);
    QCOMPARE(restoreEvents, (QStringList{QStringLiteral("reset"), QStringLiteral("region")}));
}

static void deleteDuringSavedBrowsePathRestore(bool onRegionChanged)
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QStringList invalidPath{QStringLiteral("europe"), QStringLiteral("missing")};
    const QStringList restoredPath{QStringLiteral("europe")};
    settings.setValue(QStringLiteral("downloads/browsePath"), invalidPath);
    settings.sync();

    auto *browser = new MapDownloads(directory.path(), QUrl::fromLocalFile(catalogPath));
    QPointer<MapDownloads> guard(browser);
    browser->setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                         {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                          QStringLiteral("France_europe")}});
    browser->setSettings(settings);
    browser->openBrowser();

    QObject observer;
    int modelResetCount = 0;
    int regionChangedCount = 0;
    bool deletedAtRestore = false;
    QObject::connect(browser, &QAbstractItemModel::modelReset, &observer, [&] {
        ++modelResetCount;
        if (!onRegionChanged && guard && guard->browsePath() == restoredPath) {
            deletedAtRestore = true;
            delete browser;
            browser = nullptr;
        }
    });
    QObject::connect(browser, &MapDownloads::regionChanged, &observer, [&] {
        ++regionChangedCount;
        if (onRegionChanged && guard && guard->browsePath() == restoredPath) {
            deletedAtRestore = true;
            delete browser;
            browser = nullptr;
        }
    });

    browser->refresh();
    QTRY_VERIFY(deletedAtRestore);
    QVERIFY(guard.isNull());
    const int resetsAtDeletion = modelResetCount;
    const int changesAtDeletion = regionChangedCount;
    QTest::qWait(50);
    QCOMPARE(modelResetCount, resetsAtDeletion);
    QCOMPARE(regionChangedCount, changesAtDeletion);
    QCOMPARE(regionChangedCount, onRegionChanged ? 1 : 0);
    QCOMPARE(settings.value(QStringLiteral("downloads/browsePath")).toStringList(), invalidPath);
    QVERIFY(modelResetCount >= 1);
}

void MapDownloadsTest::deletesOwnerDuringSavedBrowsePathReset()
{
    deleteDuringSavedBrowsePathRestore(false);
}

void MapDownloadsTest::deletesOwnerDuringSavedBrowsePathRegionChange()
{
    deleteDuringSavedBrowsePathRestore(true);
}

void MapDownloadsTest::deletesOwnerDuringDirectBrowsePathRestoreReset()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));

    MapDownloads *browser = new MapDownloads(directory.path(), QUrl::fromLocalFile(catalogPath));
    QPointer<MapDownloads> guard(browser);
    browser->setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                         {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                          QStringLiteral("France_europe")}});
    browser->refresh();
    QTRY_VERIFY(browser->activity().isEmpty());

    QObject observer;
    int modelResetCount = 0;
    int regionChangedCount = 0;
    QObject::connect(browser, &QAbstractItemModel::modelReset, &observer, [&] {
        ++modelResetCount;
        if (guard && guard->browsePath() == QStringList{QStringLiteral("europe")}) {
            delete browser;
            browser = nullptr;
        }
    });
    QObject::connect(browser, &MapDownloads::regionChanged, &observer, [&] {
        ++regionChangedCount;
    });

    QVERIFY(browser->restoreBrowsePath({QStringLiteral("europe")}));
    QVERIFY(guard.isNull());
    QCOMPARE(modelResetCount, 1);
    QCOMPARE(regionChangedCount, 0);
}
