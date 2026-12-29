#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/OnlineEngineTest.h"
#include "routing/RoutePlanner.h"

#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

void OnlineEngineTest::providerChangeDuringNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("reentry.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    int notifications = 0;
    const auto connection = connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        ++notifications;
        settings.setValue(QStringLiteral("routing/provider/car"), QStringLiteral("offline"));
        planner.m_state = RoutePlanner::Ready;
    });
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    planner.setOnlineRoutingUrl(QStringLiteral("https://example.test/route"));
    QCOMPARE(notifications, 1);
    QCOMPARE(routes.size(), 0);
    QCOMPARE(settings.value(QStringLiteral("routing/online/graphhopper/Url/car")).toString(),
             QStringLiteral("https://example.test/route"));

    settings.setValue(QStringLiteral("routing/provider/car"), QStringLiteral("graphhopper"));
    planner.m_state = RoutePlanner::Idle;
    planner.setOnlineRoutingVehicle(QStringLiteral("bike"));
    QCOMPARE(notifications, 2);
    QCOMPARE(routes.size(), 1);
    QCOMPARE(settings.value(QStringLiteral("routing/online/graphhopper/Vehicle/car")).toString(),
             QStringLiteral("bike"));
    disconnect(connection);
}

void OnlineEngineTest::nestedApiKeyNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("nested.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    QStringList providers;
    connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        providers.append(planner.routingProvider());
        if (providers.size() == 1) {
            QCOMPARE(planner.onlineRoutingApiKey(), QStringLiteral("sample"));
            planner.setOnlineRoutingApiKey(QStringLiteral("sample"));
            planner.setRoutingProvider(QStringLiteral("offline"));
            planner.m_state = RoutePlanner::Ready;
        }
    });
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    planner.setOnlineRoutingVehicle(QStringLiteral("invalid"));
    QVERIFY(providers.isEmpty());
    planner.setOnlineRoutingApiKey(QStringLiteral("sample"));
    QCOMPARE(providers, QStringList({"graphhopper", "offline"}));
    QCOMPARE(routes.size(), 0);
    QCOMPARE(planner.m_state, RoutePlanner::Ready);
}

void OnlineEngineTest::deletionDuringInstanceRename()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("rename.ini")), QSettings::IniFormat);
    QPointer<RoutePlanner> planner = new RoutePlanner(this);
    planner->setSettings(settings);
    planner->setRoutingProvider(QStringLiteral("graphhopper"));
    planner->addOnlineRoutingInstance();
    const auto id = planner->onlineRoutingInstance();
    QVERIFY(!id.isEmpty());
    connect(planner, &RoutePlanner::routingOptionsChanged, this, [&] { delete planner.data(); });
    planner->setOnlineRoutingInstanceName(QStringLiteral("Weekend"));
    QVERIFY(!planner);
    QCOMPARE(settings.value("routing/onlineInstances/" + id + "/Name").toString(), QStringLiteral("Weekend"));
}

void OnlineEngineTest::deletionBeforeOptionRecalculation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("delete.ini")), QSettings::IniFormat);
    const auto exercise = [&](auto update) {
        settings.clear();
        QPointer<RoutePlanner> planner = new RoutePlanner(this);
        planner->setSettings(settings);
        planner->setRoutingProvider(QStringLiteral("graphhopper"));
        planner->m_state = RoutePlanner::Ready;
        connect(planner, &RoutePlanner::routingOptionsChanged, this, [&] { delete planner.data(); });
        update(*planner);
        return planner.isNull();
    };
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingUrl("https://example.test/"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingVehicle("bike"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingApiKey("sample"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setRoutingProvider("offline"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineGpxFallback(!p.onlineGpxFallback()); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineGpxApproximationProfile("bike"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.addOnlineRoutingInstance(); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setConsiderTemporaryLimitations(!p.considerTemporaryLimitations()); }));
}

void OnlineEngineTest::removeSharedEngineAcrossProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings sharedSettings(directory.filePath(QStringLiteral("shared-engines.ini")), QSettings::IniFormat);
    RoutePlanner shared;
    shared.setSettings(sharedSettings);
    shared.setProfile(QStringLiteral("car"));
    shared.setRoutingProvider(QStringLiteral("graphhopper"));
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1111/car-default"));
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/car-default"));
    shared.addOnlineRoutingInstance();
    const auto retainedInstance = shared.onlineRoutingInstance();
    QVERIFY(!retainedInstance.isEmpty());
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:2222/retained"));
    shared.addOnlineRoutingInstance();
    const auto removedInstance = shared.onlineRoutingInstance();
    QVERIFY(!removedInstance.isEmpty());
    QVERIFY(removedInstance != retainedInstance);
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:3333/shared"));
    shared.setProfile(QStringLiteral("bicycle"));
    shared.setRoutingProvider(QStringLiteral("graphhopper"));
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    shared.setOnlineRoutingInstance(removedInstance);
    QCOMPARE(shared.onlineRoutingInstance(), removedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:3333/shared"));
    shared.setProfile(QStringLiteral("car"));
    QCOMPARE(shared.onlineRoutingInstance(), removedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:3333/shared"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance, removedInstance}));

    shared.removeOnlineRoutingInstance();
    QCOMPARE(shared.onlineRoutingInstance(), QString());
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/car-default"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance}));
    shared.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(shared.onlineRoutingInstance(), QString());
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance}));
    shared.setOnlineRoutingInstance(retainedInstance);
    QCOMPARE(shared.onlineRoutingInstance(), retainedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/retained"));
}

static void configureOnlineProviders(RoutePlanner &planner)
{
    QCOMPARE(planner.routingProvider(), QStringLiteral("offline"));
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1234/route"));
    planner.setOnlineRoutingVehicle(QStringLiteral("mtb"));
    planner.setOnlineRoutingApiKey(QStringLiteral("fixture-key"));
    planner.setRoutingProvider(QStringLiteral("ors"));
    planner.setOnlineRoutingVehicle(QStringLiteral("foot-hiking"));
    planner.setOnlineRoutingApiKey(QStringLiteral("ors-fixture"));
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    QCOMPARE(planner.onlineRoutingVehicle(), QStringLiteral("mtb"));
    QCOMPARE(planner.onlineRoutingApiKey(), QStringLiteral("fixture-key"));
}

static void configureGraphHopperInstances(RoutePlanner &restored, QString &firstInstance,
                                          QString &secondInstance)
{
    restored.addOnlineRoutingInstance();
    firstInstance = restored.onlineRoutingInstance();
    restored.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1111/first"));
    restored.setOnlineRoutingVehicle(QStringLiteral("foot"));
    restored.setOnlineRoutingInstanceName(QStringLiteral("Walking"));
    restored.addOnlineRoutingInstance();
    secondInstance = restored.onlineRoutingInstance();
    QVERIFY(firstInstance != secondInstance);
    restored.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:2222/second"));
    restored.setOnlineRoutingVehicle(QStringLiteral("bike"));
    restored.setOnlineRoutingInstance(firstInstance);
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/first"));
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("foot"));
    restored.setOnlineRoutingInstance(secondInstance);
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("bike"));
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/second"));
    restored.setOnlineRoutingInstance({});
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
}

void MapViewTest::onlineRoutingEngines()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    configureOnlineProviders(planner);
    if (QTest::currentTestFailed())
        return;
    settings.sync();
    QSettings reopened(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    QCOMPARE(restored.routingProvider(), QStringLiteral("graphhopper"));
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
    restored.setRoutingProvider(QStringLiteral("ors"));
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("foot-hiking"));
    QCOMPARE(restored.onlineRoutingApiKey(), QStringLiteral("ors-fixture"));
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.routingProvider(), QStringLiteral("offline"));
    restored.setProfile(QStringLiteral("car"));
    restored.setRoutingProvider(QStringLiteral("graphhopper"));
    QString firstInstance, secondInstance;
    configureGraphHopperInstances(restored, firstInstance, secondInstance);
    if (QTest::currentTestFailed())
        return;
    restored.setRoutingProvider(QStringLiteral("gpx"));
    restored.setOnlineGpxApproximate(true);
    restored.setOnlineGpxApproximationProfile(QStringLiteral("bicycle"));
    restored.setOnlineGpxTimestamps(true);
    restored.setOnlineGpxFallback(true);
    reopened.sync();
    QSettings thirdSettings(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner third;
    third.setSettings(thirdSettings);
    third.setRoutingProvider(QStringLiteral("graphhopper"));
    third.setOnlineRoutingInstance(firstInstance);
    QCOMPARE(third.onlineRoutingVehicle(), QStringLiteral("foot"));
    QCOMPARE(third.onlineRoutingInstanceName(), QStringLiteral("Walking"));
    third.setOnlineRoutingInstance(secondInstance);
    QCOMPARE(third.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/second"));
    third.removeOnlineRoutingInstance();
    QCOMPARE(third.onlineRoutingInstance(), QString());
    QCOMPARE(third.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
    third.setRoutingProvider(QStringLiteral("gpx"));
    QVERIFY(third.onlineGpxApproximate());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("bicycle"));
    QVERIFY(third.onlineGpxTimestamps());
    QVERIFY(third.onlineGpxFallback());
    third.m_calculationLifecycle.finishInitialization(true);
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(third.onlineGpxApproximate());
    QVERIFY(third.onlineGpxTimestamps());
    QVERIFY(third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("bicycle"));
    third.m_calculationLifecycle.resetPresentation(true);
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(!third.onlineGpxApproximate());
    QVERIFY(!third.onlineGpxTimestamps());
    QVERIFY(!third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("car"));
}
