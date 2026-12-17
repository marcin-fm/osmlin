#pragma once

#include "fixtures/MapDownloadFixtures.h"
#include "mapview/weather/FixtureForecastClient.h"

#include <QByteArray>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

namespace WeatherTestSupport {

inline QByteArray forecastTileArchive()
{
    const auto connection = QStringLiteral("weather-download-fixture");
    const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    db.setDatabaseName(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!db.open())
        return {};
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT image FROM tiles ORDER BY forecastdate LIMIT 1")) || !query.next())
        return {};
    const auto tiff = query.value(0).toByteArray();
    return tiff.isEmpty() ? QByteArray{} : MapDownloadFixtures::archiveBytes("forecast.tiff", tiff, false);
}

struct WeatherForecastFixture
{
    explicit WeatherForecastFixture(const QString &settingsFile = QStringLiteral("weather.ini"))
    {
        if (!directory.isValid()) {
            error = directory.errorString();
            return;
        }

        settingsPath = directory.filePath(settingsFile);
        cachePath = directory.filePath(QStringLiteral("forecast"));
        const auto archive = forecastTileArchive();
        if (archive.isEmpty()) {
            error = QStringLiteral("Could not create forecast tile archive fixture");
            return;
        }
        client = std::make_shared<FixtureForecastClient>(archive);
    }

    QTemporaryDir directory;
    QString settingsPath;
    QString cachePath;
    std::shared_ptr<FixtureForecastClient> client;
    QString error;
};

} // namespace WeatherTestSupport
