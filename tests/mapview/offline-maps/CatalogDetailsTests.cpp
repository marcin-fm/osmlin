#include <OsmAndCore/QtExtensions.h>

#include "OfflineMapsTest.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDesktopServices>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace MapViewTestSupport;

class CatalogLinkHandler : public QObject
{
    Q_OBJECT
public:
    CatalogLinkHandler() { QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "openUrl"); }
    ~CatalogLinkHandler() override { QDesktopServices::unsetUrlHandler(QStringLiteral("https")); }

    QList<QUrl> opened;

public slots:
    void openUrl(const QUrl &url) { opened.append(url); }
};

void OfflineMapsTest::rejectsStaleCatalogLinkConsent()
{
    CatalogLinkHandler handler;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions/>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    const auto catalog = [](const QString &region, const QString &url) {
        MapDownloads::PluginCatalog result;
        MapCatalog::Entry entry;
        entry.archiveName = entry.fileName = QStringLiteral("en_0.voice.zip");
        entry.title = QStringLiteral("Test voice");
        entry.type = MapCatalog::Type::Voice;
        entry.regionId = region;
        entry.sourceUrl = QUrl(QStringLiteral("https://example.test/voice.zip"));
        entry.descriptionLinks = {QVariantMap{{QStringLiteral("label"), QStringLiteral("Website")},
                                              {QStringLiteral("url"), url}}};
        result.regions.append({region, {}, QStringLiteral("Test region"), {}, {}, {}});
        result.entries.append(entry);
        return result;
    };
    const auto region = QStringLiteral("plugin:test/region");
    const auto url = QStringLiteral("https://example.test/original");
    downloads.setPluginCatalog(QStringLiteral("test"), catalog(region, url));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setFilter(QStringLiteral("Test voice"));

    // The unchanged catalog is a positive control for the external URL handler.
    for (int scenario = -1; scenario < 3; ++scenario) {
        downloads.setPluginCatalog(QStringLiteral("test"), catalog(region, url));
        const auto button = [window] {
            return sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton"));
        };
        QTRY_VERIFY(button() && button()->isVisible());
        QVERIFY(QMetaObject::invokeMethod(button(), "clicked"));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("offlineMapDetailsDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QSignalSpy errors(dialog, SIGNAL(linkError(QString)));
        QVERIFY(errors.isValid());
        auto *link = sceneItem(window->contentItem(), QStringLiteral("offlineMapDescriptionLink"));
        QTRY_VERIFY(link && link->isVisible());
        QVERIFY(QMetaObject::invokeMethod(link, "clicked"));
        auto *confirmation = window->findChild<QObject *>(QStringLiteral("offlineMapDescriptionLinkConfirmation"));
        QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("opened").toBool());
        QCOMPARE(confirmation->property("destination").toString(), url);
        if (scenario == 0)
            downloads.setPluginCatalog(QStringLiteral("test"), {});
        else if (scenario == 1)
            downloads.setPluginCatalog(QStringLiteral("test"), catalog(region, QStringLiteral("https://example.test/new")));
        else if (scenario == 2)
            downloads.setPluginCatalog(QStringLiteral("test"), catalog(QStringLiteral("plugin:test/other"), url));
        QVERIFY(QMetaObject::invokeMethod(confirmation, "accept"));
        if (scenario == -1) {
            QCOMPARE(errors.size(), 0);
            QCOMPARE(handler.opened, QList<QUrl>{QUrl(url)});
            QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        } else {
            QCOMPARE(errors.size(), 1);
            QCOMPARE(errors.at(0).at(0).toString(), QStringLiteral("This link is no longer available."));
            QCOMPARE(handler.opened, QList<QUrl>{QUrl(url)});
        }
        QTRY_VERIFY(!dialog->property("opened").toBool());
    }
}

#include "CatalogDetailsTests.moc"
