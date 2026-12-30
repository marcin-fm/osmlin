#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginMapServer.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "mapview/desktop/DesktopDrawer.h"
#include "plugins/BundledPlugins.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
#include "plugins/PluginPackages.h"
#include "routing/announcements/RecordedVoice.h"
#include "tracks/Tracks.h"
#include "places/MapMarkers.h"
#include "weather/WeatherForecast.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using PluginPackageTestSupport::writeBytes;

void PluginTest::keepsFirstPluginVoiceForSameName()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QByteArray> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            requests.append(socket->readLine().trimmed());
            socket->readAll();
            socket->write("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
            socket->disconnectFromHost();
        });
    });
    const auto voice = [&server](const QString &owner) {
        MapDownloads::PluginCatalog result;
        MapCatalog::Entry entry;
        entry.archiveName = entry.fileName = QStringLiteral("en_0.voice.zip");
        entry.title = QStringLiteral("Test voice");
        entry.type = MapCatalog::Type::Voice;
        entry.sourceName = owner;
        entry.regionId = QStringLiteral("plugin:") + owner + QStringLiteral("/region");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(owner));
        result.regions.append({entry.regionId, {}, owner, {}, {}, {}});
        result.entries.append(entry);
        return result;
    };
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setPluginCatalog(QStringLiteral("b.plugin"), voice(QStringLiteral("b.plugin")));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin")));
    QTRY_COMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString(),
                 QStringLiteral("a.plugin"));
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
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("offlineMapDetailsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(dialog->property("archiveName").toString(), QStringLiteral("en_0.voice.zip"));
    QTRY_COMPARE(dialog->property("details").toMap().value(QStringLiteral("regionId")).toString(),
                 QStringLiteral("plugin:a.plugin/region"));
    auto *oldSource = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsSource"));
    QVERIFY(oldSource && oldSource->isVisible());
    QCOMPARE(oldSource->property("text").toString(), QStringLiteral("Source: a.plugin"));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), {});
    QCOMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString(),
             QStringLiteral("b.plugin"));
    QCOMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("regionId")).toString(),
             QStringLiteral("plugin:b.plugin/region"));
    QTRY_VERIFY(!dialog->property("opened").toBool()
                || (dialog->property("archiveName").toString() == QStringLiteral("en_0.voice.zip")
                    && dialog->property("details").toMap().value(QStringLiteral("regionId")).toString()
                        == QStringLiteral("plugin:b.plugin/region")
                    && dialog->property("details").toMap().value(QStringLiteral("sourceName")).toString()
                        == QStringLiteral("b.plugin")));
    if (!dialog->property("opened").toBool()) {
        QTRY_VERIFY(button() && button()->isVisible());
        const auto reopen = sceneCenter(button());
        QTest::touchEvent(window, touch).press(0, reopen, window);
        QTest::touchEvent(window, touch).release(0, reopen, window);
        QTRY_VERIFY(dialog->property("opened").toBool());
    }
    QTRY_COMPARE(dialog->property("details").toMap().value(QStringLiteral("regionId")).toString(),
                 QStringLiteral("plugin:b.plugin/region"));
    auto *source = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsSource"));
    auto *download = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload"));
    QVERIFY(source && source->isVisible());
    QCOMPARE(source->property("text").toString(), QStringLiteral("Source: b.plugin"));
    QVERIFY(download && download->isVisible() && download->isEnabled());
    const auto downloadPosition = sceneCenter(download);
    QVERIFY(QRect(QPoint(), window->size()).contains(downloadPosition));
    QTest::touchEvent(window, touch).press(0, downloadPosition, window);
    QTest::touchEvent(window, touch).release(0, downloadPosition, window);
    QTRY_VERIFY(requests.contains(QByteArrayLiteral("GET /b.plugin HTTP/1.1")));
    QVERIFY(!requests.contains(QByteArrayLiteral("GET /a.plugin HTTP/1.1")));
}

void PluginTest::protectsInstalledVoiceFromOtherOwners()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes(
        "index.xml", R"(<osmand_regions><region type="voice" name="en_0.voice.zip" timestamp="1" containerSize="1" contentSize="1"/></osmand_regions>)", true)));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps"))));
    QVERIFY(writeBytes(directory.filePath(QStringLiteral("maps/de_0.voice.zip")), "existing"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto voice = [](const QString &owner, const QString &file) {
        MapDownloads::PluginCatalog result;
        MapCatalog::Entry entry;
        entry.archiveName = entry.fileName = file;
        entry.type = MapCatalog::Type::Voice;
        entry.sourceName = owner;
        entry.regionId = QStringLiteral("plugin:") + owner + QStringLiteral("/region");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1/voice.zip"));
        result.regions.append({entry.regionId, {}, owner, {}, {}, {}});
        result.entries.append(entry);
        return result;
    };
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin"), QStringLiteral("en_0.voice.zip")));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin"), QStringLiteral("de_0.voice.zip")));
    QTRY_VERIFY(!downloads.itemDetails(QStringLiteral("en_0.voice.zip")).isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("de_0.voice.zip")).value(QStringLiteral("sourceName")).toString().isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString().isEmpty());
}

void PluginTest::rejectsSwappedGpxSubfolderDuringInstall()
{
    QTemporaryDir root;
    const QTemporaryDir outside;
    QVERIFY(root.isValid() && outside.isValid());
    const auto folder = root.filePath(QStringLiteral("tracks/season"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(writeBytes(folder + QStringLiteral("/keep.txt"), "keep"));
    const auto archive = root.filePath(QStringLiteral("walk.gpx"));
    QVERIFY(writeBytes(archive, "<gpx version=\"1.1\" creator=\"t\"><wpt lat=\"48\" lon=\"11\"/></gpx>"));
    MapCatalog::Entry entry;
    entry.type = MapCatalog::Type::Gpx;
    entry.archiveName = entry.fileName = QStringLiteral("walk.gpx");
    entry.subfolder = QStringLiteral("season");
    const auto aside = root.filePath(QStringLiteral("tracks/season-original"));
    auto control = std::make_shared<MapCatalog::InstallControl>();
    control->protectTrack = true;
    control->validateStaged = [&](const QString &) {
        if (!QDir().rename(folder, aside))
            return QStringLiteral("rename failed");
        return QFile::link(outside.path(), folder) ? QString() : QStringLiteral("link failed");
    };
    const auto error = MapCatalog::installArchive(archive, entry, root.filePath(QStringLiteral("tracks")), control);
    QVERIFY2(error.contains(QStringLiteral("plain directory")), qPrintable(error));
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
    QVERIFY(!QFileInfo::exists(aside + QStringLiteral("/walk.gpx")));
    QVERIFY(!QDir(aside).entryList(QDir::Files | QDir::Hidden).isEmpty());

    // Pre-staging: the subfolder is already a link, so nothing may be created outside.
    QVERIFY(QFile::remove(folder));
    QVERIFY(QFile::link(outside.path(), folder));
    entry.fileName = QStringLiteral("second.gpx");
    auto second = std::make_shared<MapCatalog::InstallControl>();
    second->protectTrack = true;
    const auto linked = MapCatalog::installArchive(archive, entry, root.filePath(QStringLiteral("tracks")), second);
    QVERIFY2(linked.contains(QStringLiteral("plain directory")), qPrintable(linked));
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
    QVERIFY(QDir(root.filePath(QStringLiteral("tracks"))).entryList(QDir::Files | QDir::Hidden).isEmpty());
}
