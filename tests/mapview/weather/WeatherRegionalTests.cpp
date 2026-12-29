#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/weather/WeatherForecastFixture.h"
#include "mapview/weather/WeatherTestSupport.h"
#include "weather/WeatherForecast.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QtTest>

using WeatherTestSupport::installedRegionsKey;
using WeatherTestSupport::markWeatherRegionsStale;

void WeatherTest::refreshesRegionalWeatherForecast()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(QPointF(24, 56.8), QPointF(24.4, 57.1))};
    fixture.client->frames = 73;
    auto now = QDateTime(QDate(2030, 1, 15), QTime(12, 30), QTimeZone::UTC).toMSecsSinceEpoch();
    const auto clock = [&now] { return now; };
    QString path;
    QVariantList previousTimes;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
        QCOMPARE(forecast.updateInterval(), WeatherForecast::Manual);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), region);
        forecast.setUpdateInterval(WeatherForecast::Daily);
        QCOMPARE(fixture.client->urlCount(), 73);
        path = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(QFileInfo::exists(path));
        previousTimes = forecast.times();
        QCOMPARE(previousTimes.size(), 73);
        QVERIFY(previousTimes.constFirst().toDateTime().toMSecsSinceEpoch() < now);
        QVERIFY(previousTimes.constLast().toDateTime().toMSecsSinceEpoch() > now);
        settings.sync();
    }

    fixture.client->clearUrls();
    markWeatherRegionsStale(settings, {region});
    now += 24 * 60 * 60 * 1000;
    fixture.client->skip = 72;
    fixture.client->frames = 73;
    {
        WeatherForecast restored(settings, fixture.cachePath, fixture.client,
                                 nullptr, nullptr, {}, clock);
        // The restored forecast briefly becomes idle before the queued refresh starts.
        QTRY_VERIFY_WITH_TIMEOUT(settings.value(QStringLiteral("weather/file")).toString() != path, 30000);
        QTRY_VERIFY(!restored.busy());
        QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
        QCOMPARE(restored.downloadedRegion(), region);
        QCOMPARE(fixture.client->urlCount(), 73);
        QVERIFY(restored.error().isEmpty());
        const auto refreshed = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(refreshed != path && QFileInfo::exists(refreshed));
        QVERIFY(!QFileInfo::exists(path));
        QVariantList expectedTimes;
        for (const auto &time : previousTimes) {
            if (time.toDateTime().toMSecsSinceEpoch() > now)
                expectedTimes.append(time);
        }
        expectedTimes.append(previousTimes.constLast().toDateTime().addDays(1));
        QCOMPARE(restored.times(), expectedTimes);
        restored.setWifiOnly(true);
        restored.clear();
        QVERIFY(restored.downloadedRegion().isEmpty());
        QVERIFY(!restored.wifiOnly());
    }
}

void WeatherTest::preservesWeatherOnIncompleteRefresh()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    fixture.client->frames = 2;
    const auto now = QDate(2026, 1, 15).startOfDay().addSecs(30 * 60);
    const auto clock = [now] { return now.toMSecsSinceEpoch(); };
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(QStringLiteral("latvia"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    const auto previousTimes = forecast.times();
    QCOMPARE(previousTimes.size(), 2);
    QVERIFY(previousTimes.constFirst().toDateTime() < now);
    QVERIFY(previousTimes.constLast().toDateTime() > now);

    fixture.client->clearUrls();
    fixture.client->skip = 2;
    fixture.client->frames = 5;
    QVERIFY(forecast.downloadRegion(QStringLiteral("latvia"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    const auto refreshed = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(refreshed != path);
    QVERIFY(!forecast.times().contains(previousTimes.constFirst()));
    QCOMPARE(forecast.times().constFirst(), previousTimes.constLast());
    QCOMPARE(forecast.times().size(), 4);
    QVERIFY(forecast.times().constLast().toDateTime() > previousTimes.constLast().toDateTime());
    QVERIFY(QFileInfo::exists(refreshed));
    QVERIFY(!QFileInfo::exists(path));
    QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files).size(), 1);
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.times(), forecast.times());
}

static void preserveInstalledForecast(WeatherTestSupport::WeatherForecastFixture &fixture,
                                      const QString &region, QString &path, QVariantList &times)
{
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    const QVariantList changedBounds{QRectF(24, 56.8, .4, .3), QRectF(-100, 40, .1, .1)};
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, [] { return true; });
    QVERIFY(forecast.downloadRegion(region, bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    path = settings.value(QStringLiteral("weather/file")).toString();
    times = forecast.times();
    QVERIFY(!times.isEmpty());
    forecast.setWifiOnly(true);
    forecast.setUpdateInterval(WeatherForecast::Daily);
    settings.sync();
    const auto installedRegion = [&] { return settings.value(installedRegionsKey).toMap().value(region).toMap(); };
    const auto original = installedRegion();
    QCOMPARE(original.value(QStringLiteral("path")).toString(), path);
    QVERIFY(QFileInfo(path).isFile());
    const struct Refresh {
        int frames;
        QVariantList coverage;
        bool ecmwf;
    } failures[] = {
        {2, bounds, true},         // Partial result from another model.
        {2, changedBounds, false}, // Incomplete new coverage.
        {0, bounds, false},        // Every frame fails.
    };
    for (const auto &[frames, refreshBounds, ecmwf] : failures) {
        fixture.client->clearUrls();
        fixture.client->frames = frames;
        QVERIFY(forecast.downloadRegion(region, refreshBounds, ecmwf));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(installedRegion(), original);
        QVERIFY(QFileInfo(path).isFile());
        QCOMPARE(forecast.times(), times);
    }
    fixture.client->waitForCancel = true;
    QVERIFY(forecast.downloadRegion(region, bounds, false));
    QTRY_VERIFY(fixture.client->waiting.load());
    forecast.cancelDownload();
    QTRY_VERIFY(!forecast.busy());
    QVERIFY(fixture.client->cancellationObserved.load());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
    QCOMPARE(forecast.times(), times);
    QCOMPARE(installedRegion(), original);
    QVERIFY(QFileInfo(path).isFile());
}

void WeatherTest::weatherRefreshRecoveryAcrossRestart()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    const auto region = QStringLiteral("latvia");
    QString path;
    QVariantList times;
    preserveInstalledForecast(fixture, region, path, times);
    if (QTest::currentTestFailed())
        return;
    fixture.client->clearUrls();
    {
        QSettings settings(fixture.settingsPath, QSettings::IniFormat);
        WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr, [] { return false; });
        QTRY_VERIFY(!restored.busy());
        QCOMPARE(restored.downloadedRegion(), region);
        QCOMPARE(restored.times(), times);
        QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
        QVERIFY(restored.wifiOnly());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(fixture.client->urlCount(), 0);
        QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files), QStringList{QFileInfo(path).fileName()});
    }
}

void WeatherTest::retainsDownloadedWeatherRegions()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto latvia = QStringLiteral("latvia");
    const auto estonia = QStringLiteral("estonia");
    const QVariantList latviaBounds{QRectF(QPointF(24, 56.8), QPointF(24.4, 57.1))};
    const QVariantList estoniaBounds{QRectF(QPointF(24.6, 59.3), QPointF(24.9, 59.5))};
    QString latviaPath;
    QString estoniaPath;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(latvia, latviaBounds, false, QStringLiteral("Latvia")));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), latvia);
        latviaPath = settings.value(QStringLiteral("weather/file")).toString();

        fixture.client->clearUrls();
        QVERIFY(forecast.downloadRegion(estonia, estoniaBounds, false, QStringLiteral("Estonia")));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), estonia);
        estoniaPath = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(latviaPath != estoniaPath);
        QVERIFY(QFileInfo::exists(latviaPath));
        QVERIFY(QFileInfo::exists(estoniaPath));
        QCOMPARE(forecast.installedRegions().size(), 2);
        // A refresh with data only for the first of two distant tiles must not
        // replace the previous complete region with a geographically partial one.
        fixture.client->clearUrls();
        fixture.client->frames = 1;
        QVERIFY(forecast.downloadRegion(estonia, {QRectF(24.6, 59.3, .3, .2),
                                                   QRectF(-100, 40, .1, .1)}, false));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), estoniaPath);
        QVERIFY(QFileInfo::exists(estoniaPath));
        fixture.client->frames = 2;
        for (const auto &item : forecast.installedRegions()) {
            const auto metadata = item.toMap();
            const auto path = metadata.value(QStringLiteral("id")).toString() == latvia ? latviaPath : estoniaPath;
            QCOMPARE(metadata.value(QStringLiteral("size")).toLongLong(), QFileInfo(path).size());
            QVERIFY(metadata.value(QStringLiteral("lastRefresh")).toDateTime().isValid());
        }

        fixture.client->clearUrls();
        fixture.client->waitForCancel = true;
        QVERIFY(forecast.downloadRegion(latvia, latviaBounds, false));
        QTRY_VERIFY(fixture.client->waiting.load());
        forecast.cancelDownload();
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), estonia);
        QCOMPARE(forecast.installedRegions().size(), 2);
        QVERIFY(forecast.openRegion(latvia));
        QTRY_VERIFY(!forecast.busy());
        forecast.setUpdateInterval(WeatherForecast::Daily);
        forecast.setWifiOnly(true);
        QVERIFY(forecast.openRegion(estonia));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.updateInterval(), WeatherForecast::Manual);
        QVERIFY(!forecast.wifiOnly());
    }

    fixture.client->clearUrls();
    WeatherForecast restored(settings, fixture.cachePath, fixture.client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QCOMPARE(restored.installedRegions().size(), 2);
    for (const auto &item : restored.installedRegions()) {
        const auto metadata = item.toMap();
        QVERIFY(metadata.value(QStringLiteral("lastRefresh")).toDateTime().isValid());
        QVERIFY(metadata.value(QStringLiteral("size")).toLongLong() > 0);
    }
    QVERIFY(restored.openRegion(latvia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), latvia);
    QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
    QVERIFY(restored.wifiOnly());
    QCOMPARE(fixture.client->urlCount(), 0);
    restored.clear();
    QCOMPARE(restored.installedRegions().size(), 1);
    QVERIFY(!QFileInfo::exists(latviaPath));
    QVERIFY(QFileInfo::exists(estoniaPath));
    QVERIFY(restored.openRegion(estonia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::refreshesInactiveWeatherRegion()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto latvia = QStringLiteral("latvia");
    const auto estonia = QStringLiteral("estonia");
    const auto fileKey = QStringLiteral("weather/file");
    QString latviaPath;
    QString estoniaPath;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(latvia, {QRectF(24, 56.8, .4, .3)}, false));
        QTRY_VERIFY(!forecast.busy());
        latviaPath = settings.value(fileKey).toString();
        forecast.setUpdateInterval(WeatherForecast::Daily);
        fixture.client->clearUrls();
        QVERIFY(forecast.downloadRegion(estonia, {QRectF(24.6, 59.3, .3, .2)}, false));
        QTRY_VERIFY(!forecast.busy());
        estoniaPath = settings.value(fileKey).toString();
    }

    const auto stale = markWeatherRegionsStale(settings, {latvia}).value(latvia).toMap();
    fixture.client->clearUrls();

    WeatherForecast restored(settings, fixture.cachePath, fixture.client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QCOMPARE(restored.updateInterval(), WeatherForecast::Manual);
    QCOMPARE(settings.value(fileKey).toString(), estoniaPath);
    QCOMPARE(fixture.client->urlCount(), 73);
    const auto refreshed = settings.value(installedRegionsKey).toMap().value(latvia).toMap();
    const auto refreshedPath = refreshed.value(QStringLiteral("path")).toString();
    QVERIFY(refreshedPath != latviaPath && QFileInfo::exists(refreshedPath));
    QVERIFY(!QFileInfo::exists(latviaPath));
    QVERIFY(QFileInfo::exists(estoniaPath));
    const auto lastRefresh = QStringLiteral("lastRefresh");
    const auto updated = refreshed.value(lastRefresh).toLongLong();
    QVERIFY(updated > stale.value(lastRefresh).toLongLong());
    int matches = 0;
    for (const auto &item : restored.installedRegions()) {
        const auto metadata = item.toMap();
        if (metadata.value(QStringLiteral("id")).toString() != latvia)
            continue;
        ++matches;
        QCOMPARE(metadata.value(lastRefresh).toDateTime().toMSecsSinceEpoch(), updated);
        QCOMPARE(metadata.value(QStringLiteral("size")).toLongLong(), QFileInfo(refreshedPath).size());
    }
    QCOMPARE(matches, 1);
    QVERIFY(restored.openRegion(latvia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
    QCOMPARE(fixture.client->urlCount(), 73);
}

void WeatherTest::refreshesQueuedWeatherRegionsWithoutOpenForecast()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const QStringList regions{QStringLiteral("estonia"), QStringLiteral("latvia")};
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        for (const auto &region : regions) {
            fixture.client->clearUrls();
            QVERIFY(forecast.downloadRegion(region, {QRectF(24, 56.8, .4, .3)}, false));
            QTRY_VERIFY(!forecast.busy());
            forecast.setUpdateInterval(WeatherForecast::Daily);
        }
    }

    const auto installed = markWeatherRegionsStale(settings, regions);
    // A selected file that disappeared must not prevent the independent
    // scheduled region queue from running at startup.
    settings.setValue(QStringLiteral("weather/currentRegion"), QStringLiteral("missing"));
    settings.setValue(QStringLiteral("weather/file"), fixture.directory.filePath(QStringLiteral("missing.tifsqlite")));
    fixture.client->clearUrls();
    fixture.client->frames = 0;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QTRY_COMPARE_WITH_TIMEOUT(fixture.client->urlCount(), 146, 30000);
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(settings.value(installedRegionsKey).toMap(), installed);
        for (const auto &region : regions)
            QVERIFY(QFileInfo::exists(installed.value(region).toMap().value(QStringLiteral("path")).toString()));
    }

    fixture.client->clearUrls();
    fixture.client->frames = 200;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QTRY_COMPARE_WITH_TIMEOUT(fixture.client->urlCount(), 146, 30000);
        QTRY_VERIFY(!forecast.busy());
        const auto refreshed = settings.value(installedRegionsKey).toMap();
        for (const auto &region : regions) {
            const auto oldEntry = installed.value(region).toMap();
            const auto newEntry = refreshed.value(region).toMap();
            QVERIFY(newEntry.value(QStringLiteral("path")) != oldEntry.value(QStringLiteral("path")));
            QCOMPARE(newEntry.value(QStringLiteral("interval")).toInt(), int(WeatherForecast::Daily));
            QVERIFY(QFileInfo::exists(newEntry.value(QStringLiteral("path")).toString()));
            QVERIFY(!QFileInfo::exists(oldEntry.value(QStringLiteral("path")).toString()));
        }
    }
}

void WeatherTest::weatherWifiOnlyDefersUpdates()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    bool wifi = true;
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QString path;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, [&] { return wifi; });
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        path = settings.value(QStringLiteral("weather/file")).toString();
        forecast.setWifiOnly(true);
        forecast.setUpdateInterval(WeatherForecast::Daily);
    }
    markWeatherRegionsStale(settings, {region});
    wifi = false;
    fixture.client->clearUrls();
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, [&] { return wifi; });
        QTRY_VERIFY(!forecast.busy());
        QTest::qWait(100);
        QCOMPARE(fixture.client->urlCount(), 0);
        QVERIFY(!forecast.downloadRegion(region, bounds, false));
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QVERIFY(QFileInfo::exists(path));
        wifi = true;
        // Changing the interval requests a scheduling pass immediately.
        forecast.setUpdateInterval(WeatherForecast::TwiceDaily);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.client->urlCount() != 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!forecast.busy(), 30000);
        QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
        QVERIFY(settings.value(QStringLiteral("weather/file")).toString() != path);
    }
}
