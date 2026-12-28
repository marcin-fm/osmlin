#include "Obd2ReadingTest.h"
#include "MapViewTest.h"

#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "sensors/Obd2Adapter.h"
#include "sensors/Obd2GattTransport.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/DrawerSwipe.h"
#include "mapview/CheckedTouch.h"

#include <QBuffer>
#include <QAccessible>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cstring>

using namespace MapViewTestSupport;

namespace {
class TestAdapter final : public QIODevice
{
public:
    TestAdapter() { open(ReadWrite | Unbuffered); }

    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return incoming.size() + QIODevice::bytesAvailable(); }

    void respond(const QByteArray &response)
    {
        incoming += response;
        emit readyRead();
    }

    QList<QByteArray> requests;

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const qint64 count = std::min(maxSize, qint64(incoming.size()));
        memcpy(data, incoming.constData(), count);
        incoming.remove(0, count);
        return count;
    }

    qint64 writeData(const char *data, qint64 size) override
    {
        requests.append(QByteArray(data, size));
        return size;
    }

private:
    QByteArray incoming;
};
}

void MapViewTest::decodesObd2Readings()
{
    using Reading = Obd2Session::Reading;
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "010d\rSEARCHING...\r41 0D 40\r>"), 64);
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "410D00"), 0);
    QCOMPARE(Obd2Session::decodeReading(Reading::EngineRpm, "41 0C 1A F8\r>"), 1726);
    QCOMPARE(Obd2Session::decodeReading(Reading::EngineRpm, "010C\rSEARCHING...\r41 0C 1A\rF8\r>"), 1726);
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "41\r0D\r40\r>"), 64);
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "410D20\r410D40\r>"), 32);
    QVERIFY(!Obd2Session::decodeReading(Reading::EngineRpm, "41 0C 1A\rGG\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::EngineRpm, "010C\rSEARCHING...\r41 0C\r1A\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::EngineRpm, "41 0D 1A\rF8\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "41\rNO DATA\r0D40\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "41\r0D40\r410C10\r>"));
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "BUS INIT...41 0D 40\r>"), 64);
    QCOMPARE(Obd2Session::decodeReading(Reading::EngineRpm, "BUSINIT410C1AF8\r>"), 1726);
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "BUS INIT...410C40\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "BUS INIT...410DGG\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "BUS INIT...410D\r40\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "BUS INIT...410D4000\r>"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "BUS INIT...NO DATA\r>"));
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "BUS INIT...\r410D40\r>"), 64);
    QCOMPARE(Obd2Session::decodeReading(Reading::Speed, "BUS INIT...410C40\r410D20\r>"), 32);
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "410C02"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "410D0G"));
    QVERIFY(!Obd2Session::decodeReading(Reading::Speed, "410D"));
    QVERIFY(!Obd2Session::decodeReading(Reading::EngineRpm, "410C7F"));
    QVERIFY(!Obd2Session::decodeReading(Reading::EngineRpm, "NO DATA"));
}

void Obd2ReadingTest::convertsVehicleMetrics()
{
    using Reading = Obd2Session::Reading;
    QCOMPARE(Obd2Session::decodeMetric(Reading::CoolantTemperature, "410500"), -40.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::OilTemperature, "415C82"), 90.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::FuelPressure, "410A32"), 150.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::FuelLevel, "412FFF"), 100.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::BatteryVoltage, "41423039"), 12.345);
    QCOMPARE(Obd2Session::decodeMetric(Reading::FuelRate, "415E0064"), 5.0);
    QVERIFY(!Obd2Session::decodeMetric(Reading::CoolantTemperature, "410C0000"));
}

void Obd2ReadingTest::validatesAdapterVoltageResponse()
{
    using Reading = Obd2Session::Reading;
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "AT RV\r12.6V\r>"), 12.6);
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "AT\tRV\r12.6V\r>"), 12.6);
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "atrv\r 12.6 v\r>"), 12.6);
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "0V\r>"), 0.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "0.0V>"), 0.0);
    QCOMPARE(Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "99.9V>"), 99.9);
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.6V EXTRA\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "NO DATA\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12x6V>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.6>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12..6V\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, ".126V>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.V>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12\r.6V\r>"));
    // Whitespace around a reading is valid, but never join digits or pick
    // one of two competing readings from a single adapter response.
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "AT RV\r1 2.6V\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.\t6V\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "ATRV\r12.6V\r13.1V\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12>6V\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.6V\rNO DATA\r>"));
    QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.6V\rERROR\r>"));
    for (const QByteArray &error : {"?", "STOPPED", "UNABLE TO CONNECT"}) {
        QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, "12.6V\r" + error + "\r>"));
        QVERIFY(!Obd2Session::decodeMetric(Reading::AdapterBatteryVoltage, error + "\r12.6V\r>"));
    }
}

void Obd2ReadingTest::rejectsInvalidVoltage_data()
{
    QTest::addColumn<QByteArray>("response");
    QTest::addColumn<bool>("clears");
    QTest::newRow("malformed") << QByteArray("ATRV\r12x6V\r") << false;
    QTest::newRow("unsupported") << QByteArray("ATRV\r?\r") << false;
    QTest::newRow("no-data") << QByteArray("ATRV\rNO DATA\r") << true;
}

void Obd2ReadingTest::rejectsInvalidVoltage()
{
    QFETCH(QByteArray, response);
    QFETCH(bool, clears);
    using Reading = Obd2Session::Reading;
    TestAdapter transport;
    Obd2Session session;
    session.start(transport);
    transport.respond("ELM327\r>");
    for (int i = 0; i < 5; ++i)
        transport.respond("OK\r>");
    for (int round = 0; round < 2; ++round) {
        for (int i = 0; i < 48 && transport.requests.constLast() != "ATRV\r"; ++i) {
            transport.respond(transport.requests.constLast() == "0142\r" ? "41423039\r>" : "?\r>");
            QVERIFY(session.m_poll.isActive());
            session.m_poll.stop();
            session.sendCommand();
        }
        QCOMPARE(transport.requests.constLast(), "ATRV\r");
        if (round == 0) {
            transport.respond("ATRV\r12.6V\r>");
            QVERIFY(session.m_poll.isActive());
            session.m_poll.stop();
            session.sendCommand();
        }
    }
    QSignalSpy changes(&session, &Obd2Session::readingsChanged);
    transport.respond(response);
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage).value_or(-1), 12.6);
    QCOMPARE(changes.size(), 0);
    transport.respond(">");
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage).value_or(-1), clears ? -1.0 : 12.6);
    QCOMPARE(session.reading(Reading::BatteryVoltage).value_or(-1), 12.345);
    QCOMPARE(changes.size(), clears ? 1 : 0);
}

void MapViewTest::pollsObd2AdapterVoltage()
{
    TestAdapter transport;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("vehicle.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    Obd2Adapter adapter(settings);
    const auto pluginId = QStringLiteral("osmand.odb");
    QVERIFY(!plugins.activeIds().contains(pluginId));

    {
        QQmlApplicationEngine fallbackEngine;
        auto *fallbackWindow = loadMainWindow(fallbackEngine, {
            {QStringLiteral("obd2Adapter"), QVariant::fromValue(&adapter)}});
        QVERIFY(fallbackWindow);
        QVERIFY(fallbackWindow->property("plugins").isNull());
        QVERIFY(fallbackWindow->property("obd2Adapter").value<QObject *>() == &adapter);
        QVERIFY(fallbackWindow->property("vehicleMetricsActive").toBool());
    }

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 540},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                           {QStringLiteral("obd2Adapter"), QVariant::fromValue(&adapter)}});
    QVERIFY(window);
    QVERIFY(window->metaObject()->indexOfProperty("vehicleMetricsActive") >= 0);
    QVERIFY(!window->property("vehicleMetricsActive").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("vehicleMetricsActive").toBool());
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        return control && control->isEnabled() && CheckedTouch::tapControl(window, touch, control);
    };
    QTRY_VERIFY(item("compactMapMenu") && item("compactMapMenu")->isVisible());
    QVERIFY(tap(item("compactMapMenu")));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *vehicleMetrics = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-obd2AdapterAction"));
    QVERIFY(vehicleMetrics);
    auto *scroll = vehicleMetrics->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, vehicleMetrics, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(tap(vehicleMetrics));
    QVERIFY(layersReady(window));
    auto *page = item("obd2AdapterPage");
    QVERIFY(page);
    auto *voltage = item("obd2Metric-adapterBatteryVoltage");
    auto *ecuVoltage = item("obd2Metric-batteryVoltage");
    QVERIFY(voltage && ecuVoltage);
    QVERIFY(!voltage->isVisible());

    connect(&adapter.m_session, &Obd2Session::initialized, &adapter,
            [&adapter] { adapter.setState(Obd2Adapter::Connected); });
    adapter.m_session.start(transport);
    transport.respond("ELM327\r>");
    for (int i = 0; i < 5; ++i)
        transport.respond("OK\r>");
    QTRY_VERIFY(voltage->isVisible());
    QCOMPARE(voltage->property("text").toString(), QStringLiteral("Adapter battery voltage: —"));
    const auto pollUntilVoltage = [&] {
        for (int i = 0; i < 48 && transport.requests.constLast() != "ATRV\r"; ++i) {
            transport.respond(transport.requests.constLast() == "0142\r" ? "41423039\r>" : "?\r>");
            QVERIFY(adapter.m_session.m_poll.isActive());
            adapter.m_session.m_poll.stop();
            adapter.m_session.sendCommand();
        }
        QCOMPARE(transport.requests.constLast(), "ATRV\r");
    };
    pollUntilVoltage();
    QVERIFY(!adapter.metrics().contains(QStringLiteral("adapterBatteryVoltage")));
    transport.respond("ATRV\r12.");
    QVERIFY(!adapter.metrics().contains(QStringLiteral("adapterBatteryVoltage")));
    transport.respond("6V\r");
    QVERIFY(!adapter.metrics().contains(QStringLiteral("adapterBatteryVoltage")));
    transport.respond(">");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(adapter.metrics().value(QStringLiteral("batteryVoltage")).toDouble(), 12.345);
    QTRY_COMPARE(voltage->property("text").toString(), QStringLiteral("Adapter battery voltage: 12.6 V"));
    QTRY_COMPARE(ecuVoltage->property("text").toString(), QStringLiteral("Battery voltage: 12.3 V"));
    saveScreenshot(window, QStringLiteral("phone-obd2-adapter-voltage.png"));

    QSignalSpy readings(&adapter, &Obd2Adapter::readingsChanged);
    QSignalSpy failures(&adapter.m_session, &Obd2Session::failed);
    QSignalSpy states(&adapter, &Obd2Adapter::stateChanged);
    QTRY_COMPARE(transport.requests.constLast(), "010D\r");
    pollUntilVoltage();
    const auto beforeMalformed = readings.size();
    transport.respond("ATRV\r12x");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(readings.size(), beforeMalformed);
    transport.respond("6V\r");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(readings.size(), beforeMalformed);
    transport.respond(">");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(adapter.metrics().value(QStringLiteral("batteryVoltage")).toDouble(), 12.345);
    QCOMPARE(readings.size(), beforeMalformed);
    QCOMPARE(failures.size(), 0);
    QCOMPARE(states.size(), 0);
    QCOMPARE(adapter.state(), Obd2Adapter::Connected);
    QCOMPARE(voltage->property("text").toString(), QStringLiteral("Adapter battery voltage: 12.6 V"));

    QTRY_COMPARE(transport.requests.constLast(), "010D\r");
    pollUntilVoltage();
    transport.respond("ATRV\r?\r>");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(adapter.metrics().value(QStringLiteral("batteryVoltage")).toDouble(), 12.345);
    QTRY_COMPARE(transport.requests.constLast(), "010D\r");
    pollUntilVoltage();
    const auto beforeNoData = readings.size();
    transport.respond("ATRV\rNO ");
    transport.respond("DATA\r");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    QCOMPARE(adapter.metrics().value(QStringLiteral("batteryVoltage")).toDouble(), 12.345);
    QCOMPARE(readings.size(), beforeNoData);
    QCOMPARE(voltage->property("text").toString(), QStringLiteral("Adapter battery voltage: 12.6 V"));
    transport.respond(">");
    QVERIFY(!adapter.metrics().contains(QStringLiteral("adapterBatteryVoltage")));
    QCOMPARE(readings.size(), beforeNoData + 1);
    QCOMPARE(adapter.metrics().value(QStringLiteral("batteryVoltage")).toDouble(), 12.345);
    QTRY_COMPARE(voltage->property("text").toString(), QStringLiteral("Adapter battery voltage: —"));
    QCOMPARE(ecuVoltage->property("text").toString(), QStringLiteral("Battery voltage: 12.3 V"));

    QTRY_COMPARE(transport.requests.constLast(), "010D\r");
    pollUntilVoltage();
    transport.respond("ATRV\r12.6V\r>");
    QCOMPARE(adapter.metrics().value(QStringLiteral("adapterBatteryVoltage")).toDouble(), 12.6);
    const auto beforeDisconnect = readings.size();
    const auto statesBeforeDisconnect = states.size();
    transport.close();
    QVERIFY(!adapter.metrics().contains(QStringLiteral("adapterBatteryVoltage")));
    QVERIFY(!adapter.metrics().contains(QStringLiteral("batteryVoltage")));
    QCOMPARE(readings.size(), beforeDisconnect + 1);
    QCOMPARE(failures.size(), 1);
    QCOMPARE(states.size(), statesBeforeDisconnect + 1);
    QCOMPARE(adapter.state(), Obd2Adapter::Idle);
}

void MapViewTest::reconnectsObd2AdapterVoltage()
{
    using Reading = Obd2Session::Reading;
    TestAdapter oldTransport;
    TestAdapter freshTransport;
    Obd2Session session;
    QSignalSpy initialized(&session, &Obd2Session::initialized);
    QSignalSpy readings(&session, &Obd2Session::readingsChanged);
    QSignalSpy failures(&session, &Obd2Session::failed);

    const auto initialize = [&](TestAdapter &transport) {
        QVERIFY(!transport.requests.isEmpty());
        QCOMPARE(transport.requests.constLast(), QByteArray("ATZ\r"));
        transport.respond("ELM327\r>");
        for (const QByteArray &command : {"ATE0\r", "ATL0\r", "ATSP0\r", "ATH0\r", "ATS0\r"}) {
            QVERIFY(!transport.requests.isEmpty());
            QCOMPARE(transport.requests.constLast(), command);
            transport.respond("OK\r>");
        }
        QVERIFY(!transport.requests.isEmpty());
        QCOMPARE(transport.requests.constLast(), QByteArray("010D\r"));
    };
    const auto reachVoltage = [&](TestAdapter &transport) {
        for (int i = 0; i < 48; ++i) {
            QVERIFY(!transport.requests.isEmpty());
            if (transport.requests.constLast() == "ATRV\r")
                break;
            transport.respond("?\r>");
            QVERIFY(session.m_poll.isActive());
            session.m_poll.stop();
            session.sendCommand();
        }
        QVERIFY(!transport.requests.isEmpty());
        QCOMPARE(transport.requests.constLast(), QByteArray("ATRV\r"));
    };

    session.start(oldTransport);
    initialize(oldTransport);
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(initialized.size(), 1);
    reachVoltage(oldTransport);
    QVERIFY(!QTest::currentTestFailed());
    oldTransport.respond("ATRV\r12.6V\r>");
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage), 12.6);
    QVERIFY(session.m_poll.isActive());
    session.m_poll.stop();
    session.sendCommand();
    reachVoltage(oldTransport);
    QVERIFY(!QTest::currentTestFailed());
    oldTransport.respond("ATRV\r99.");
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage), 12.6);

    session.start(freshTransport);
    QVERIFY(!session.reading(Reading::AdapterBatteryVoltage));
    const auto afterReplacement = readings.size();
    oldTransport.respond("9V\r>");
    QCOMPARE(readings.size(), afterReplacement);
    QVERIFY(!session.reading(Reading::AdapterBatteryVoltage));
    QCOMPARE(initialized.size(), 1);
    initialize(freshTransport);
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(initialized.size(), 2);
    reachVoltage(freshTransport);
    QVERIFY(!QTest::currentTestFailed());
    freshTransport.respond("ATRV\r14.2V\r>");
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage), 14.2);
    const auto afterFresh = readings.size();
    oldTransport.respond("ATRV\r17.5V\r>");
    oldTransport.close();
    QCOMPARE(readings.size(), afterFresh);
    QCOMPARE(failures.size(), 0);
    QCOMPARE(session.reading(Reading::AdapterBatteryVoltage), 14.2);
    freshTransport.close();
    QCOMPARE(failures.size(), 1);
    QVERIFY(!session.reading(Reading::AdapterBatteryVoltage));
}

void MapViewTest::pollsObd2Adapter()
{
    TestAdapter adapter;
    Obd2Session session;
    QSignalSpy initialized(&session, &Obd2Session::initialized);
    QSignalSpy readings(&session, &Obd2Session::readingsChanged);
    QSignalSpy failures(&session, &Obd2Session::failed);

    session.start(adapter);
    QCOMPARE(adapter.requests, QList<QByteArray>{"ATZ\r"});
    adapter.respond("ATZ\rELM327 v1.5\r");
    QCOMPARE(adapter.requests.size(), 1);
    adapter.respond(">");
    for (const QByteArray &command : {"ATE0\r", "ATL0\r", "ATSP0\r", "ATH0\r", "ATS0\r"}) {
        QCOMPARE(adapter.requests.constLast(), command);
        adapter.respond("OK\r>");
    }
    QCOMPARE(initialized.size(), 1);
    QCOMPARE(adapter.requests.constLast(), "010D\r");
    adapter.respond("41 0D 1E\r>");
    QCOMPARE(session.speedKmh(), 30);
    QVERIFY(session.m_speedExpiry.isActive());
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010C\r", 2000);
    adapter.respond("410C0FA0>");
    QCOMPARE(session.engineRpm(), 1000);
    QCOMPARE(readings.size(), 2);

    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
    adapter.respond("NO DATA EXTRA\r>");
    QCOMPARE(session.speedKmh(), 30);
    QVERIFY(session.reading(Obd2Session::Reading::Speed).has_value());
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "0105\r", 2000);
    adapter.respond("41057B\r>");
    QCOMPARE(session.reading(Obd2Session::Reading::CoolantTemperature), 83.0);
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
    const auto signalsBeforeSpeedNoData = readings.size();
    adapter.respond("010D\rSEARCHING...\rBUS INIT...NO DATA\r>");
    QCOMPARE(session.speedKmh(), -1);
    QCOMPARE(readings.size(), signalsBeforeSpeedNoData + 1);
    QVERIFY(!session.m_speedExpiry.isActive());
    QVERIFY(!session.reading(Obd2Session::Reading::Speed).has_value());
    QCOMPARE(session.engineRpm(), 1000);
    QCOMPARE(session.reading(Obd2Session::Reading::CoolantTemperature), 83.0);
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010C\r", 2000);
    adapter.respond("BUS INIT...NO DATA\r>");
    QCOMPARE(session.engineRpm(), -1);
    QVERIFY(!session.m_rpmExpiry.isActive());
    QVERIFY(!session.reading(Obd2Session::Reading::EngineRpm).has_value());
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
    adapter.respond("410D28\r>");
    QCOMPARE(session.speedKmh(), 40);
    QVERIFY(session.m_speedExpiry.isActive());
    const auto signalsBeforeExpiry = readings.size();
    QVERIFY(QMetaObject::invokeMethod(&session.m_speedExpiry, "timeout", Qt::DirectConnection));
    QCOMPARE(session.speedKmh(), -1);
    QCOMPARE(readings.size(), signalsBeforeExpiry + 1);
    QVERIFY(!session.m_speedExpiry.isActive());
    QVERIFY(QMetaObject::invokeMethod(&session.m_speedExpiry, "timeout", Qt::DirectConnection));
    QCOMPARE(readings.size(), signalsBeforeExpiry + 1);
    for (const QByteArray &metric : {"010F\r", "0146\r", "015C\r", "010A\r",
                                     "012F\r", "0104\r", "0111\r", "0142\r",
                                     "011F\r", "015E\r", "ATRV\r", "0105\r"}) {
        QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), metric, 2000);
        adapter.respond(metric == "0105\r" ? "NO DATA\r>" : "?\r>");
        if (metric != "0105\r") {
            QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
            adapter.respond("410D28\r>");
            QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010C\r", 2000);
            adapter.respond("?\r>");
            QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
            adapter.respond("410D28\r>");
        }
    }
    QVERIFY(!session.reading(Obd2Session::Reading::CoolantTemperature).has_value());
    QCOMPARE(session.speedKmh(), 40);
    adapter.close();
    QCOMPARE(failures.size(), 1);
    QCOMPARE(session.speedKmh(), -1);
    QCOMPARE(session.engineRpm(), -1);
    QVERIFY(readings.size() >= 7);
}

void MapViewTest::handlesObd2ConnectionFailures()
{
    Obd2Session session;
    QSignalSpy failures(&session, &Obd2Session::failed);

    QBuffer closed;
    session.start(closed);
    QCOMPARE(failures.size(), 1);

    TestAdapter adapter;
    session.start(adapter);
    adapter.respond("ELM327\r>");
    adapter.respond("?\r>");
    QCOMPARE(failures.size(), 2);

    session.start(adapter);
    adapter.respond(QByteArray(4097, 'X'));
    QCOMPARE(failures.size(), 3);

    session.start(adapter);
    QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 4, 5000);
    QCOMPARE(session.speedKmh(), -1);
    QCOMPARE(session.engineRpm(), -1);

    session.start(adapter);
    adapter.respond("ELM327\r>");
    for (int i = 0; i < 5; ++i)
        adapter.respond("OK\r>");
    adapter.respond("410D1E\r>");
    QCOMPARE(session.speedKmh(), 30);
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010C\r", 2000);
    adapter.respond("UNABLE TO CONNECT EXTRA\r>");
    QCOMPARE(failures.size(), 4);
    QCOMPARE(session.speedKmh(), 30);
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
    adapter.respond("NO DATA\rUNABLE TO CONNECT\r>");
    QCOMPARE(failures.size(), 4);
    QCOMPARE(session.speedKmh(), 30);
    QVERIFY(session.reading(Obd2Session::Reading::Speed).has_value());
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "0105\r", 2000);
    adapter.respond("?\r>");
    QTRY_COMPARE_WITH_TIMEOUT(adapter.requests.constLast(), "010D\r", 2000);
    adapter.respond("010D\rSEARCHING...\rUNABLE TO CONNECT\r>");
    QCOMPARE(failures.size(), 5);
    QCOMPARE(session.speedKmh(), -1);
    QVERIFY(!session.reading(Obd2Session::Reading::Speed).has_value());
    QCOMPARE(failures.constLast().at(0).toString(),
             QStringLiteral("The OBD adapter could not connect to the vehicle."));
}

void MapViewTest::restoresObd2ConnectionTransport()
{
    using Characteristic = QLowEnergyCharacteristic;
    QCOMPARE(Obd2GattTransport::subscriptionValue(Characteristic::Notify),
             Characteristic::CCCDEnableNotification);
    QCOMPARE(Obd2GattTransport::subscriptionValue(Characteristic::Indicate),
             Characteristic::CCCDEnableIndication);
    QVERIFY(Obd2GattTransport::subscriptionValue(Characteristic::Read).isEmpty());
    QVERIFY(Obd2GattTransport::canWrite(Characteristic::Write));
    QVERIFY(Obd2GattTransport::canWrite(Characteristic::WriteNoResponse));
    QVERIFY(!Obd2GattTransport::canWrite(Characteristic::Read));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("vehicle.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("plugins/osmand.odb/adapter");
    QVariantMap saved{
        {QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AB")},
        {QStringLiteral("name"), QStringLiteral("Vehicle adapter")},
    };
    settings.setValue(key, saved);
    const Obd2Adapter classic(settings);
    QCOMPARE(classic.savedTransport(), Obd2Adapter::Classic);
    saved.insert(QStringLiteral("transport"), QStringLiteral("le"));
    saved.insert(QStringLiteral("service"), QStringLiteral("{0000fff0-0000-1000-8000-00805f9b34fb}"));
    settings.setValue(key, saved);
    Obd2Adapter le(settings);
    le.setAutoReconnect(true);
    QVERIFY(Obd2Adapter(settings).autoReconnect());
    le.setEnabled(true);
    le.m_retryArmed = true;
    le.fail(QStringLiteral("link lost"));
    QVERIFY(le.m_retryTimer.isActive());
    le.disconnectDevice();
    QVERIFY(!le.m_retryTimer.isActive());
    QVERIFY(!le.m_retryArmed);
    le.m_retryArmed = true;
    le.fail(QStringLiteral("link lost"));
    QVERIFY(le.m_retryTimer.isActive());
    le.setEnabled(false);
    QVERIFY(!le.m_retryTimer.isActive());
    le.setAutoReconnect(false);
    QCOMPARE(le.savedAddress(), classic.savedAddress());
    QCOMPARE(le.savedName(), classic.savedName());
    QCOMPARE(le.savedTransport(), Obd2Adapter::BluetoothLe);
    le.reconnect();
    QCOMPARE(le.state(), Obd2Adapter::Idle);
    le.forgetDevice();
    QVERIFY(le.savedAddress().isEmpty());
    QCOMPARE(le.savedTransport(), Obd2Adapter::Classic);
    QVERIFY(!settings.contains(key));
}

static void openAdapterFromDrawer(QQuickWindow *window)
{
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *row = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-obd2AdapterAction"));
    QVERIFY(row);
    auto *drawerScroll = row->parentItem();
    while (drawerScroll && !drawerScroll->property("contentY").isValid())
        drawerScroll = drawerScroll->parentItem();
    QVERIFY(drawerScroll);
    auto *touch = QTest::createTouchDevice();
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, drawerScroll, row, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(row->isVisible() && row->isEnabled());
    const auto rowPoint = sceneCenter(row);
    QVERIFY(QRect(QPoint(), window->size()).contains(rowPoint));
    QTest::touchEvent(window, touch).press(0, rowPoint, window);
    QTest::touchEvent(window, touch).release(0, rowPoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(layersReady(window));
}

static bool tapAdapterControl(QQuickWindow *window, QPointingDevice *touch, const QString &name)
{
    const auto readyControl = [&]() -> QQuickItem * {
        auto *control = sceneItem(window->contentItem(), name);
        return control && control->isVisible() && control->isEnabled() ? control : nullptr;
    };
    if (!QTest::qWaitFor([&] { return readyControl() != nullptr; }, 5000))
        return false;
    window->grabWindow();
    return CheckedTouch::tapControl(window, touch, readyControl());
}

void MapViewTest::configuresObd2WithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("vehicle.ini")), QSettings::IniFormat);
    const auto pluginId = QStringLiteral("osmand.odb");
    const auto adapterKey = QStringLiteral("plugins/osmand.odb/adapter");
    const auto widgetId = QStringLiteral("obd_speed");
    settings.setValue(adapterKey, QVariantMap{
        {QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AB")},
        {QStringLiteral("name"), QStringLiteral("Test vehicle adapter")},
        {QStringLiteral("transport"), QStringLiteral("le")},
    });
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    Obd2Adapter adapter(settings);

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("obd2Adapter"), QVariant::fromValue(&adapter)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());

    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };

    auto *touch = QTest::createTouchDevice();
    auto *action = window->findChild<QObject *>(QStringLiteral("obd2AdapterAction"));
    QVERIFY(action && !action->property("visible").toBool());
    QVERIFY(window->metaObject()->indexOfProperty("vehicleMetricsActive") >= 0);
    QVERIFY(!window->property("vehicleMetricsActive").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("vehicleMetricsActive").toBool());
    QTRY_VERIFY(adapter.enabled() && action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!window->property("vehicleMetricsActive").toBool());
    QTRY_VERIFY(!adapter.enabled() && !action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("vehicleMetricsActive").toBool());
    QTRY_VERIFY(adapter.enabled() && action->property("visible").toBool());
    openAdapterFromDrawer(window);
    if (QTest::currentTestFailed())
        return;
    auto *page = item(QStringLiteral("obd2AdapterPage"));
    QVERIFY(page);
    auto *forget = item(QStringLiteral("forgetObd2Adapter"));
    QVERIFY(forget);
    QVERIFY(forget->isVisible());
    QTRY_VERIFY(page->mapToScene(QPointF()).x() == 0);
    QTRY_VERIFY(item(QStringLiteral("scanObd2LeAdapters"))
                && item(QStringLiteral("scanObd2LeAdapters"))->isVisible());
    saveScreenshot(window, QStringLiteral("phone-obd2-adapter.png"));
    adapter.fail(QStringLiteral("Adapter connection lost"));
    auto *error = item(QStringLiteral("obd2AdapterError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), adapter.error());
    QCOMPARE(adapter.error(), QStringLiteral("Adapter connection lost"));
    QVERIFY(tapAdapterControl(window, touch, QStringLiteral("forgetObd2Adapter")));
    QTRY_VERIFY(adapter.savedAddress().isEmpty());
    QTRY_VERIFY(adapter.error().isEmpty());
    QTRY_VERIFY(!error->isVisible());
    QTRY_VERIFY(!forget->isVisible());
    QVERIFY(!settings.contains(adapterKey));
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("obd2AdapterPage")), "closeRequested"));
    QVERIFY(layersReady(window));

    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(tapAdapterControl(window, touch, QStringLiteral("configureMapWidgets")));
    QVERIFY(layersReady(window));
    const auto widgetsPage = QStringLiteral("widgetsPage");
    QTRY_VERIFY(item(widgetsPage));
    auto *scroll = item(widgetsPage)->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    const auto overflow = scroll->property("contentHeight").toReal()
        + scroll->property("bottomMargin").toReal() - scroll->property("height").toReal();
    if (overflow > 0)
        QVERIFY(scroll->setProperty("contentY", scroll->property("originY").toReal() + overflow));
    const auto checkbox = QStringLiteral("showWidget-") + widgetId;
    QVERIFY(tapAdapterControl(window, touch, checkbox));
    QTRY_VERIFY(item(checkbox) && item(checkbox)->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(item(widgetsPage), "closeRequested"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("profilesPage")), "closeRequested"));
    QVERIFY(layersReady(window));
    const auto widget = QStringLiteral("mapWidget-") + widgetId;
    QTRY_VERIFY(item(widget) && item(widget)->isVisible());
    QCOMPARE(item(widget)->property("text").toString(), QStringLiteral("—"));
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!adapter.enabled() && !item(widget)->isVisible());
}
