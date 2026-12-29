#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/weather/WeatherForecastFixture.h"
#include "mapview/weather/WeatherTestSupport.h"
#include "weather/WeatherForecast.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QSettings>
#include <QtTest>

using WeatherTestSupport::installedRegionsKey;
using WeatherTestSupport::markWeatherRegionsStale;

void WeatherTest::weatherDownloadClockCancellationAndClear()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    WeatherForecast *owner = nullptr;
    bool armed = false;
    bool observedBusy = false;
    bool observedDownloading = false;
    auto clock = [&] {
        if (armed) {
            armed = false;
            observedBusy = owner->busy();
            observedDownloading = owner->downloading();
            owner->cancelDownload();
            owner->clear();
        }
        return qint64(2000000000000);
    };
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    owner = &forecast;
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(QStringLiteral("original"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(QFileInfo::exists(path));
    fixture.client->clearUrls();
    armed = true;
    QVERIFY(forecast.downloadRegion(QStringLiteral("cancelled"), bounds, false));
    QVERIFY(observedBusy);
    QVERIFY(observedDownloading);
    QTRY_VERIFY(!forecast.busy());
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("original"));
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(!settings.value(installedRegionsKey).toMap().contains(QStringLiteral("cancelled")));
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files).size(), 1);
}

void WeatherTest::weatherDownloadClockDestroysOwner()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    QPointer<WeatherForecast> forecast;
    auto clock = [&] { delete forecast.data(); return qint64(2000000000000); };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    auto *raw = forecast.data();
    QVERIFY(!raw->downloadRegion(QStringLiteral("latvia"), {QRectF(24, 56.8, .4, .3)}, false));
    QVERIFY(forecast.isNull());
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::weatherPendingClockPreservesPriorWatcherFile()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    QPointer<WeatherForecast> forecast;
    bool destroy = false;
    auto clock = [&] {
        if (destroy)
            delete forecast.data();
        return qint64(2000000000000);
    };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast->downloadRegion(QStringLiteral("original"), bounds, false));
    QTRY_VERIFY(!forecast->busy());
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(QFileInfo::exists(path));
    fixture.client->clearUrls();
    destroy = true;
    auto *raw = forecast.data();
    QVERIFY(!raw->downloadRegion(QStringLiteral("next"), bounds, false));
    QVERIFY(forecast.isNull());
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files).size(), 1);
}

void WeatherTest::weatherAutomaticClockEligibilityAndRetry()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    WeatherForecast *owner = nullptr;
    qint64 now = 2000000000000;
    bool armed = false;
    bool changed = false;
    int calls = 0;
    auto clock = [&] {
        if (armed && ++calls == 2) {
            changed = true;
            owner->setUpdateInterval(WeatherForecast::Manual);
        }
        return now;
    };
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    owner = &forecast;
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(region, bounds, false));
    QTRY_VERIFY(!forecast.busy());
    forecast.setUpdateInterval(WeatherForecast::Daily);
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(QFileInfo::exists(path));
    fixture.client->clearUrls();
    now += 24 * 60 * 60 * 1000;
    armed = true;
    forecast.setUpdateInterval(WeatherForecast::TwiceDaily);
    QVERIFY(changed);
    QCOMPARE(calls, 2);
    QVERIFY(!forecast.busy());
    QVERIFY(!forecast.downloading());
    QCOMPARE(forecast.downloadedRegion(), region);
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(forecast.updateInterval(), WeatherForecast::Manual);

    armed = false;
    forecast.setUpdateInterval(WeatherForecast::Daily);
    QVERIFY(!forecast.busy());
    QCOMPARE(fixture.client->urlCount(), 0);
    now += 15 * 60 * 1000 - 1;
    forecast.setUpdateInterval(WeatherForecast::TwiceDaily);
    QVERIFY(!forecast.busy());
    QCOMPARE(fixture.client->urlCount(), 0);
    now += 1;
    forecast.setUpdateInterval(WeatherForecast::Daily);
    QVERIFY(forecast.busy());
    QTRY_VERIFY(!forecast.busy());
    QVERIFY(fixture.client->urlCount() > 0);
}

void WeatherTest::automaticWeatherRefreshSkipsWifiForNotDueRegion()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const qint64 now = 2000000000000;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(region, {QRectF(24, 56.8, .4, .3)}, false));
        QTRY_VERIFY(!forecast.busy());
    }
    auto installed = settings.value(installedRegionsKey).toMap();
    auto entry = installed.value(region).toMap();
    entry.insert(QStringLiteral("wifiOnly"), true);
    entry.insert(QStringLiteral("interval"), int(WeatherForecast::Daily));
    entry.insert(QStringLiteral("lastRefresh"), now - 1000);
    installed.insert(region, entry);
    settings.setValue(installedRegionsKey, installed);
    fixture.client->clearUrls();
    int wifiChecks = 0;
    const auto wifi = [&] { ++wifiChecks; return true; };
    const auto clock = [now] { return now; };
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi, clock);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(wifiChecks, 0);
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(settings.value(installedRegionsKey).toMap().value(region).toMap(), entry);
}

void WeatherTest::automaticWeatherRefreshRechecksWifiFallback()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    const qint64 now = 2000000000000;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
    }
    auto installed = settings.value(installedRegionsKey).toMap();
    auto entry = installed.value(region).toMap();
    entry.remove(QStringLiteral("wifiOnly"));
    entry.insert(QStringLiteral("interval"), int(WeatherForecast::Daily));
    entry.insert(QStringLiteral("lastRefresh"), now - 24 * 60 * 60 * 1000);
    installed.insert(region, entry);
    settings.setValue(installedRegionsKey, installed);
    settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), true);
    fixture.client->clearUrls();
    int wifiChecks = 0;
    const auto wifi = [&] {
        ++wifiChecks;
        settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), false);
        return true;
    };
    const auto clock = [now] { return now; };
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr,
                             wifi, clock);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(wifiChecks, 1);
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(settings.value(installedRegionsKey).toMap().value(region).toMap(), entry);
}

void WeatherTest::automaticWeatherRefreshRechecksWifiFallbackDuringStart()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    qint64 now = 2000000000000;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr,
                                 {}, [&] { return now; });
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
    }

    auto installed = settings.value(installedRegionsKey).toMap();
    auto entry = installed.value(region).toMap();
    entry.remove(QStringLiteral("wifiOnly"));
    entry.insert(QStringLiteral("interval"), int(WeatherForecast::Daily));
    entry.insert(QStringLiteral("lastRefresh"), now - 24 * 60 * 60 * 1000);
    installed.insert(region, entry);
    settings.setValue(installedRegionsKey, installed);
    settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), true);
    fixture.client->clearUrls();

    int wifiChecks = 0;
    auto wifi = [&] {
        ++wifiChecks;
        if (wifiChecks == 2)
            settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), false);
        return true;
    };
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr,
                             wifi, [&] { return now; });
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(wifiChecks, 2);
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(settings.value(installedRegionsKey).toMap().value(region).toMap(), entry);

    settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), true);
    restored.setUpdateInterval(WeatherForecast::Weekly);
    QCOMPARE(wifiChecks, 2);
    QCOMPARE(fixture.client->urlCount(), 0);
    auto retryEntry = entry;
    retryEntry.insert(QStringLiteral("interval"), int(WeatherForecast::Weekly));
    QCOMPARE(settings.value(installedRegionsKey).toMap().value(region).toMap(), retryEntry);

    now += 15 * 60 * 1000;
    restored.setUpdateInterval(WeatherForecast::Daily);
    QCOMPARE(wifiChecks, 4);
    QVERIFY(restored.busy());
    QTRY_VERIFY(!restored.busy());
    QVERIFY(fixture.client->urlCount() > 0);
}

void WeatherTest::weatherCompletionClockDestroysOwner()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    QPointer<WeatherForecast> forecast;
    int calls = 0;
    auto clock = [&] {
        if (++calls == 2)
            delete forecast.data();
        return qint64(2000000000000);
    };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    QVERIFY(forecast->downloadRegion(QStringLiteral("latvia"), {QRectF(24, 56.8, .4, .3)}, false));
    QTRY_VERIFY(forecast.isNull());
    QCOMPARE(calls, 2);
    QVERIFY(!settings.value(installedRegionsKey).toMap().contains(QStringLiteral("latvia")));
    QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files).size(), 0);
}

void WeatherTest::weatherStaleClockDestroysOwner()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    QPointer<WeatherForecast> forecast;
    bool armed = false;
    auto clock = [&] {
        if (armed)
            delete forecast.data();
        return qint64(2000000000000);
    };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, clock);
    QVERIFY(forecast->downloadRegion(QStringLiteral("latvia"), {QRectF(24, 56.8, .4, .3)}, false));
    QTRY_VERIFY(!forecast->busy());
    QVERIFY(!forecast->times().isEmpty());
    armed = true;
    auto *raw = forecast.data();
    raw->stale();
    QVERIFY(forecast.isNull());
}

void WeatherTest::weatherMutableCallbacksRetainState()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), true);
    int observedWifi = 0;
    int observedClock = 0;
    auto wifi = [count = 0, &observedWifi]() mutable { observedWifi = ++count; return true; };
    auto clock = [count = 0, &observedClock]() mutable {
        observedClock = ++count;
        return qint64(2000000000000) + count;
    };
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi, clock);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(QStringLiteral("first"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    const int firstWifi = observedWifi;
    const int firstClock = observedClock;
    QVERIFY(forecast.downloadRegion(QStringLiteral("second"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY(observedWifi > firstWifi);
    QVERIFY(observedClock > firstClock);
}

void WeatherTest::weatherRefreshWifiCallbackCannotReenterScan()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        forecast.setWifiOnly(true);
        forecast.setUpdateInterval(WeatherForecast::Daily);
    }
    markWeatherRegionsStale(settings, {region});
    fixture.client->clearUrls();
    WeatherForecast *owner = nullptr;
    int calls = 0;
    bool changed = false;
    auto wifi = [&] {
        ++calls;
        if (!changed) {
            changed = true;
            owner->setUpdateInterval(WeatherForecast::Manual);
        }
        return true;
    };
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi);
    owner = &restored;
    QTRY_VERIFY(changed);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(calls, 1);
    QCOMPARE(fixture.client->urlCount(), 0);
    QCOMPARE(restored.updateInterval(), WeatherForecast::Manual);
}

void WeatherTest::weatherDownloadRejectsReentrantCatalogReplacement()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(QStringLiteral("first"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("first"));
    QVERIFY(fixture.client->urlCount() >= fixture.client->frames);
    fixture.client->clearUrls();
    const auto path = QUrl::fromLocalFile(settings.value(QStringLiteral("weather/file")).toString());
    QVERIFY(!forecast.downloadRegion(QStringLiteral("bad"), {}, false));
    QString replacementError;
    connect(&forecast, &WeatherForecast::errorChanged, &forecast, [&] {
        if (forecast.error().isEmpty()) {
            const auto replace = forecast.beginCatalogReplacement(path);
            replacementError = replace ? replace(QString()) : QStringLiteral("missing rejection");
        }
    });
    QVERIFY(forecast.downloadRegion(QStringLiteral("second"), bounds, false));
    QVERIFY(!replacementError.isEmpty());
    QVERIFY(replacementError != QStringLiteral("missing rejection"));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QVERIFY(fixture.client->urlCount() > 0);
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("second"));
}

void WeatherTest::weatherRefreshWifiCallbackDestroysOwner()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    settings.setValue(installedRegionsKey, QVariantMap{
        {QStringLiteral("latvia"), QVariantMap{
            {QStringLiteral("interval"), int(WeatherForecast::Daily)},
            {QStringLiteral("wifiOnly"), true},
            {QStringLiteral("lastRefresh"), 1},
            {QStringLiteral("bounds"), QVariantList{QRectF(24, 56.8, .4, .3)}}}}});
    QPointer<WeatherForecast> forecast;
    bool called = false;
    auto wifi = [&] { called = true; delete forecast.data(); return true; };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi);
    QTRY_VERIFY(called);
    QVERIFY(forecast.isNull());
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::weatherRefreshSecondWifiCallbackRemovesCurrentRegion()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        forecast.setWifiOnly(true);
        forecast.setUpdateInterval(WeatherForecast::Daily);
    }
    markWeatherRegionsStale(settings, {region});
    fixture.client->clearUrls();
    WeatherForecast *owner = nullptr;
    int calls = 0;
    auto wifi = [&] {
        if (++calls == 2)
            owner->clear();
        return true;
    };
    WeatherForecast restored(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi);
    owner = &restored;
    QTRY_VERIFY(calls >= 2);
    QTRY_VERIFY(!restored.busy());
    QVERIFY(!settings.value(installedRegionsKey).toMap().contains(region));
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::weatherDownloadErrorClearReentry()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(!forecast.downloadRegion(QStringLiteral("bad"), {}, false));
    QVERIFY(!forecast.error().isEmpty());
    bool invoked = false;
    bool nestedStarted = true;
    connect(&forecast, &WeatherForecast::errorChanged, &forecast, [&] {
        if (forecast.error().isEmpty()) {
            invoked = true;
            nestedStarted = forecast.downloadRegion(QStringLiteral("nested"), bounds, false);
        }
    });
    QVERIFY(forecast.downloadRegion(QStringLiteral("outer"), bounds, false));
    QVERIFY(invoked);
    QVERIFY(!nestedStarted);
    QTRY_VERIFY(!forecast.busy());
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("outer"));
    QVERIFY(!settings.value(installedRegionsKey).toMap().contains(QStringLiteral("nested")));
}

void WeatherTest::weatherDownloadCallbackDestroysOwner()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("weatherUpdates/wifiOnly"), true);
    QPointer<WeatherForecast> forecast;
    const auto wifi = [&] { delete forecast.data(); return true; };
    forecast = new WeatherForecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, wifi);
    auto *raw = forecast.data();
    QVERIFY(!raw->downloadRegion(QStringLiteral("latvia"), {QRectF(24, 56.8, .4, .3)}, false));
    QVERIFY(forecast.isNull());
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::weatherRefreshErrorClearRemovesCurrentRegion()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    qint64 now = 2000000000000;
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client, nullptr, nullptr, {}, [&] { return now; });
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(region, bounds, false));
    QTRY_VERIFY(!forecast.busy());
    forecast.setUpdateInterval(WeatherForecast::Daily);
    QVERIFY(!forecast.downloadRegion(QStringLiteral("bad"), {}, false));
    QVERIFY(!forecast.error().isEmpty());
    fixture.client->clearUrls();
    bool cleared = false;
    connect(&forecast, &WeatherForecast::errorChanged, &forecast, [&] {
        if (forecast.error().isEmpty()) {
            cleared = true;
            forecast.clear();
        }
    });
    now += 24 * 60 * 60 * 1000;
    forecast.setUpdateInterval(WeatherForecast::TwiceDaily);
    QVERIFY(cleared);
    QVERIFY(!forecast.busy());
    QVERIFY(!settings.value(installedRegionsKey).toMap().contains(region));
    QCOMPARE(fixture.client->urlCount(), 0);
}

void WeatherTest::weatherRefreshReentrySkipsRemovedRegion()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const auto activeRegion = QStringLiteral("second");
    const QVariantList validBounds{QRectF(24, 56.8, .4, .3)};
    QString activePath;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(forecast.downloadRegion(activeRegion, validBounds, false));
        QTRY_VERIFY(!forecast.busy());
        forecast.setUpdateInterval(WeatherForecast::Daily);
        activePath = settings.value(QStringLiteral("weather/file")).toString();
    }

    auto installed = settings.value(installedRegionsKey).toMap();
    auto active = installed.value(activeRegion).toMap();
    active.insert(QStringLiteral("lastRefresh"), 1);
    installed.insert(activeRegion, active);
    const auto invalidRegion = QStringLiteral("first");
    installed.insert(invalidRegion, QVariantMap{
        {QStringLiteral("interval"), int(WeatherForecast::Daily)},
        {QStringLiteral("lastRefresh"), 1},
        {QStringLiteral("bounds"), QVariantList{QRectF(181, 56.8, .4, .3)}},
    });
    settings.setValue(installedRegionsKey, installed);
    settings.sync();

    fixture.client->clearUrls();
    WeatherForecast restored(settings, fixture.cachePath, fixture.client);
    bool clearedFromErrorSignal = false;
    connect(&restored, &WeatherForecast::errorChanged, &restored, [&] {
        if (!clearedFromErrorSignal && !restored.error().isEmpty()) {
            clearedFromErrorSignal = true;
            restored.clear();
        }
    });
    QTRY_VERIFY(clearedFromErrorSignal);
    QTRY_VERIFY(!restored.busy());
    QTest::qWait(50);
    const auto afterReentry = settings.value(installedRegionsKey).toMap();
    QVERIFY(!afterReentry.contains(activeRegion));
    QCOMPARE(afterReentry.value(invalidRegion), installed.value(invalidRegion));
    QCOMPARE(fixture.client->urlCount(), 0);
    QVERIFY(!QFileInfo::exists(activePath));
}
