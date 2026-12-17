#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/weather/WeatherTestSupport.h"
#include "weather/WeatherForecast.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapDownloads.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {

QByteArray weatherFixtureBytes()
{
    QFile fixture(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    if (!fixture.open(QIODevice::ReadOnly))
        return {};
    return fixture.readAll();
}

} // namespace

void WeatherTest::managesOpenCatalogWeatherLifecycle()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto name = QStringLiteral("Test_country.tifsqlite");
    const auto path = directory.filePath(name);
    const auto bytes = weatherFixtureBytes();
    QVERIFY(!bytes.isEmpty());
    QVERIFY(writeFile(path, bytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path());
    WeatherForecast weather(settings);
    downloads.setLocalOperationGuard([&weather](const QUrl &file) { return weather.localRemovalError(file); });
    connect(&downloads, &MapDownloads::mapRemoved, &weather, &WeatherForecast::localFileRemoved);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(QFileInfo::exists(path));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 2);
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("backup"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/") + name), QByteArray("existing")));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(weather.times().size(), 2);
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), QFileInfo(path).canonicalFilePath());
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("backup/") + name)));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.times().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("weather/file")));
    downloads.changeLocalMap(name, true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    QTRY_VERIFY(!weather.busy());
    QCOMPARE(weather.times().size(), 2);
    downloads.changeLocalMap(name, false, MapDownloads::Delete);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.times().isEmpty());
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY(restored.times().isEmpty());
    QVERIFY(restored.error().isEmpty());
}

void WeatherTest::opensCatalogWeatherAndRejectsBadUpdateWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto installed = directory.filePath(QStringLiteral("Test_country.tifsqlite"));
    const auto data = weatherFixtureBytes();
    QVERIFY(!data.isEmpty());
    QVERIFY(writeFile(installed, data));
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\" timestamp=\"4102444800000\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes("Weather_Test_country.tifsqlite", QByteArray("invalid"), false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
    downloads.setSettings(settings);
    WeatherForecast weather(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("weather"), QVariant::fromValue(&weather)},
                                           {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}},
                                  MainWindowReady::AlwaysMaximizedExposed);
    QVERIFY(window);
    QTRY_VERIFY(window->visibility() == QWindow::Maximized || window->visibility() == QWindow::FullScreen);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Weather));
    auto *touch = QTest::createTouchDevice();
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("updateMapButton")); };
    QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(!downloads.error().isEmpty());
    auto *error = window->findChild<QQuickItem *>(QStringLiteral("offlineMapsError"));
    QVERIFY(error);
    QPointF errorCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(error, errorCenter) &&
                window->contentItem()->contains(errorCenter));
    QTRY_COMPARE(error->property("text").toString(), downloads.error());
    const auto currentError = error->property("text").toString();
    QVERIFY(!currentError.isEmpty());
    const auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), currentError);
    QSignalSpy swaps(window, &QQuickWindow::frameSwapped);
    window->update();
    QVERIFY(swaps.wait());
    saveScreenshot(window, QStringLiteral("phone-weather-update-failure.png"));
    QFile retained(installed);
    QVERIFY(retained.open(QIODevice::ReadOnly));
    QCOMPARE(retained.readAll(), data);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isVisible() && row()->isEnabled());
    QVERIFY(weather.times().isEmpty());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_VERIFY(!weather.busy());
    QTRY_COMPARE(weather.times().size(), 2);
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    delete window;
    QCoreApplication::processEvents();
}

void WeatherTest::importsCatalogWeatherAfterRestart()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto member = QByteArray("Weather_Test_country.tifsqlite");
    const auto data = weatherFixtureBytes();
    QVERIFY(!data.isEmpty());
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes(member, data, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        WeatherForecast weather(settings);
        QVERIFY(weather.openForecast(QUrl::fromLocalFile(QDir(maps).filePath(QStringLiteral("Test_country.tifsqlite"))), false));
        QTRY_VERIFY(!weather.busy());
        QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
        QCOMPARE(weather.times().size(), 2);
        QVERIFY(writeFile(archive, archiveBytes(member, QByteArray("invalid"), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(weather.times().size(), 2);
    }
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(restored.times().size(), 2);
}

void WeatherTest::replacesOpenCatalogWeatherSafely()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto member = QByteArray("Weather_Test_country.tifsqlite");
    const auto installed = QDir(maps).filePath(QStringLiteral("Test_country.tifsqlite"));
    const auto original = weatherFixtureBytes();
    QVERIFY(!original.isEmpty());
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes(member, original, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
        downloads.setSettings(settings);
        WeatherForecast weather(settings);
        downloads.setWeatherReplacementHooks([&](const QUrl &file) { return weather.beginCatalogReplacement(file); },
                                             [&](bool installedOk) { weather.finishCatalogReplacement(installedOk); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(weather.openForecast(QUrl::fromLocalFile(installed), false));
        QTRY_VERIFY(!weather.busy());
        QCOMPARE(weather.times().size(), 2);

        const auto candidate = directory.filePath(QStringLiteral("candidate.tifsqlite"));
        QVERIFY(writeFile(candidate, original));
        {
            const auto connection = QStringLiteral("weather-replacement-fixture");
            const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(candidate);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE tiles ADD COLUMN source TEXT")));
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='ecmwf'")));
        }
        QFile bad(candidate);
        QVERIFY(bad.open(QIODevice::ReadOnly));
        QVERIFY(writeFile(archive, archiveBytes(member, bad.readAll(), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(weather.times().size(), 2);
        QFile preserved(installed);
        QVERIFY(preserved.open(QIODevice::ReadOnly));
        QCOMPARE(preserved.readAll(), original);
        preserved.close();

        {
            const auto connection = QStringLiteral("weather-success-fixture");
            const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(candidate);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='gfs'")));
            QVERIFY(query.exec(QStringLiteral("DELETE FROM tiles WHERE forecastdate=(SELECT MAX(forecastdate) FROM tiles)")));
        }
        QFile good(candidate);
        QVERIFY(good.open(QIODevice::ReadOnly));
        QVERIFY(writeFile(archive, archiveBytes(member, good.readAll(), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(weather.times().size(), 1);
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), QFileInfo(installed).canonicalFilePath());
    }
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(restored.times().size(), 1);
}

void WeatherTest::separatesWeatherPackageSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("mixed.tifsqlite"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_WEATHER_FIXTURE), path));
    {
        const auto connection = QStringLiteral("mixed-weather-fixture");
        const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE tiles ADD COLUMN source TEXT")));
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='gfs'")));
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='ecmwf' WHERE forecastdate=(SELECT MAX(forecastdate) FROM tiles)")));
    }
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 1);
    QCOMPARE(weather.times().first().toDateTime().toMSecsSinceEpoch(), 1742472000000LL);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), true));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(!weather.error().isEmpty(), "An unaligned ECMWF frame must not replace the GFS forecast");
    QCOMPARE(weather.times().first().toDateTime().toMSecsSinceEpoch(), 1742472000000LL);
}
