#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/DrawerSwipe.h"
#include "mapview/CheckedTouch.h"

#include "settings/ApplicationProfiles.h"
#include "sensors/AntHeartRateSensor.h"
#include "plugins/BundledPlugins.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/Obd2Adapter.h"
#include "sensors/CyclingSensor.h"
#include "sensors/MotionSensorSelection.h"
#include "tracks/recording/RecordingSensors.h"
#include "sensors/BleTemperatureMeasurement.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QBluetoothAddress>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::ordersHeartRateAndObdDevicesByNameAndAddress()
{
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale::c());
    const auto restoreLocale = qScopeGuard([previousLocale] { QLocale::setDefault(previousLocale); });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    HeartRateSensor heartRate(settings, profiles);
    Obd2Adapter obd(settings);
    const auto addDevice = [&](const QString &address, const QString &name) {
        const QBluetoothDeviceInfo device(QBluetoothAddress(address), name, 0);
        heartRate.m_devices.insert(address, device);
        obd.m_devices.insert(address, device);
    };
    addDevice(QStringLiteral("00:00:00:00:00:03"), QStringLiteral("Alpha"));
    addDevice(QStringLiteral("00:00:00:00:00:01"), QStringLiteral("Zulu"));
    addDevice(QStringLiteral("00:00:00:00:00:02"), QStringLiteral("Alpha"));

    const QVariantList expected{
        QVariantMap{{"name", "Alpha"}, {"address", "00:00:00:00:00:02"}},
        QVariantMap{{"name", "Alpha"}, {"address", "00:00:00:00:00:03"}},
        QVariantMap{{"name", "Zulu"}, {"address", "00:00:00:00:00:01"}},
    };
    QCOMPARE(heartRate.devices(), expected);
    QCOMPARE(obd.devices(), expected);
}

void MapViewTest::receivesAntHeartRateFrames()
{
    const auto packet = QByteArray::fromHex("a4094e00840000003412077234");
    QByteArray buffer;
    QVERIFY(AntHeartRateSensor::readFrames(buffer, QByteArray::fromHex("001122") + packet.left(5)).isEmpty());
    QCOMPARE(buffer, packet.left(5));

    auto corrupt = packet;
    corrupt[corrupt.size() - 1] = 0;
    const auto frames = AntHeartRateSensor::readFrames(buffer, packet.mid(5) + corrupt + packet);
    QCOMPARE(frames.size(), 2);
    QVERIFY(buffer.isEmpty());
    for (const auto &frame : frames)
        QCOMPARE(AntHeartRateSensor::decodeMeasurement(frame).value_or(0), 114);

    auto frame = frames.first();
    frame.payload[0] = 1;
    QVERIFY(!AntHeartRateSensor::decodeMeasurement(frame));
    frame.payload[0] = 0;
    frame.payload[8] = 0;
    QVERIFY(!AntHeartRateSensor::decodeMeasurement(frame));
    frame.payload[8] = static_cast<char>(255);
    QVERIFY(!AntHeartRateSensor::decodeMeasurement(frame));
    frame.id = 0x40;
    QVERIFY(!AntHeartRateSensor::decodeMeasurement(frame));

    AntHeartRateSensor sensor;
    sensor.start(0);
    QVERIFY(!sensor.running());
    sensor.setEnabled(true);
    sensor.start(65536);
    QVERIFY(!sensor.running());
    QVERIFY(!sensor.recordingHeartRate());

    // Exercise the same asynchronous delivery path as the USB session without
    // requiring an ANT stick or a radio. A failed session must clear its sample.
    AntHeartRateSensor fixture([](const std::atomic_bool &, int device, const AntHeartRateSensor::Sample &sample) {
        if (device != 42)
            return QStringLiteral("Unexpected device number");
        sample(123);
        return QStringLiteral("Synthetic adapter disconnected");
    });
    fixture.setEnabled(true);
    fixture.start(42);
    QTRY_VERIFY(!fixture.running());
    QCOMPARE(fixture.error(), QStringLiteral("Synthetic adapter disconnected"));
    QVERIFY(!fixture.connected());
    QVERIFY(!fixture.recordingHeartRate());
}

void MapViewTest::selectsMotionSensorAcrossProfileChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("motion.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    CyclingSensor cycling(settings);
    CyclingSensor running(settings, CyclingSensor::Running);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("cyclingSensor"), QVariant::fromValue(&cycling)},
        {QStringLiteral("runningSensor"), QVariant::fromValue(&running)},
    });
    QVERIFY(window);
    auto *context = QQmlEngine::contextForObject(window);
    QVERIFY(context);
    auto *devices = context->objectForName(QStringLiteral("deviceIntegrations"));
    QVERIFY(devices);
    const auto selected = [devices] { return devices->property("motionSensor").value<CyclingSensor *>(); };
    QVERIFY(!selected());
    profiles.setActive(QStringLiteral("pedestrian"));
    cycling.setState(CyclingSensor::Connected);
    QTRY_COMPARE(selected(), &cycling);
    running.setState(CyclingSensor::Connected);
    QTRY_COMPARE(selected(), &running);
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_COMPARE(selected(), &cycling);
    cycling.setState(CyclingSensor::Idle);
    QTRY_COMPARE(selected(), &running);
    running.setState(CyclingSensor::Idle);
    QTRY_VERIFY(!selected());
}

void MapViewTest::runningSensorMeasurements()
{
    const auto decode = [](const char *hex) {
        return CyclingSensor::decodeRunningMeasurement(QByteArray::fromHex(hex));
    };
    const auto base = decode("000003aa");
    QVERIFY(base);
    QCOMPARE(base->speed, 3.0);
    QCOMPARE(base->cadence, 170.0);
    QVERIFY(!base->running && !base->stride && !base->distance);

    const auto full = decode("078003b49600d2040000");
    QVERIFY(full && full->running);
    QCOMPARE(full->speed, 3.5);
    QCOMPARE(full->cadence, 180.0);
    QCOMPARE(full->stride, std::optional<double>{1.5});
    QCOMPARE(full->distance, std::optional<double>{123.4});
    const auto distance = decode("02000000d2040000");
    QVERIFY(distance && !distance->stride);
    QCOMPARE(distance->distance, full->distance);
    QVERIFY(!decode("01000000"));
    QVERIFY(!decode("02000000d20400"));
    const auto extended = decode("8f8003b49600d2040000abcd");
    QVERIFY(extended && extended->running);
    QCOMPARE(extended->speed, full->speed);
    QCOMPARE(extended->cadence, full->cadence);
    QCOMPARE(extended->stride, full->stride);
    QCOMPARE(extended->distance, full->distance);
    QVERIFY(decode("08000000"));
    QVERIFY(decode("0000000000"));
    QVERIFY(!decode("8f8003b49600d20400"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("sensors.ini")), QSettings::IniFormat);
    const auto cyclingKey = QStringLiteral("plugins/osmand.antplus/cyclingSensor");
    const auto runningKey = QStringLiteral("plugins/osmand.antplus/runningSensor");
    settings.setValue(cyclingKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AC")}});
    settings.setValue(runningKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AD")}});
    using Selection = MotionSensorSelection;
    for (const auto &profile : {QStringLiteral("pedestrian"), QStringLiteral("bicycle"), QString()}) {
        QCOMPARE(Selection::select(profile, false, false), Selection::None);
        QCOMPARE(Selection::select(profile, true, false), Selection::Cycling);
        QCOMPARE(Selection::select(profile, false, true), Selection::Running);
        QCOMPARE(Selection::select(profile, true, true),
                 profile == QStringLiteral("pedestrian") ? Selection::Running : Selection::Cycling);
    }
    CyclingSensor cycling(settings);
    CyclingSensor running(settings, CyclingSensor::Running);
    QBluetoothDeviceInfo advertised(QBluetoothAddress(QStringLiteral("01:23:45:67:89:AE")),
                                    QStringLiteral("Foot pod"), 0);
    advertised.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    running.addDiscoveredDevice(advertised);
    QVERIFY(running.devices().isEmpty());
    running.setState(CyclingSensor::Scanning);
    running.addDiscoveredDevice(advertised);
    QCOMPARE(running.devices().size(), 1);
    QCOMPARE(running.devices().first().toMap().value(QStringLiteral("address")).toString(),
             QStringLiteral("01:23:45:67:89:AE"));
    running.setState(CyclingSensor::Idle);
    QCOMPARE(cycling.savedAddress(), QStringLiteral("01:23:45:67:89:AC"));
    QCOMPARE(running.savedAddress(), QStringLiteral("01:23:45:67:89:AD"));
    QVERIFY(!running.hasDistance());
    running.updateMeasurement(QByteArray::fromHex("000003aa"));
    QVERIFY(!running.hasDistance());
    running.updateMeasurement(QByteArray::fromHex("020003aa00000000"));
    QVERIFY(running.hasDistance());
    QCOMPARE(running.distance(), 0.0);
    running.updateMeasurement(QByteArray::fromHex("078003b49600d2040000"));
    QCOMPARE(running.speed(), 3.5);
    QVERIFY(running.running());
    QCOMPARE(running.stride(), 1.5);
    QCOMPARE(running.distance(), 123.4);
    running.updateMeasurement(QByteArray::fromHex("000003aa"));
    QCOMPARE(running.speed(), 3.0);
    QVERIFY(!running.running());
    QCOMPARE(running.stride(), 1.5);
    QCOMPARE(running.distance(), 123.4);
    running.updateMeasurement(QByteArray::fromHex("01000000"));
    QCOMPARE(running.speed(), 3.0);
    running.updateMeasurement(QByteArray::fromHex("8f8003b49600d2040000abcd"));
    QCOMPARE(running.speed(), 3.5);
    QCOMPARE(running.distance(), 123.4);
    running.updateMeasurement(QByteArray::fromHex("8f0000ff0000"));
    QCOMPARE(running.speed(), 3.5);
    QCOMPARE(running.distance(), 123.4);
    // A connected sensor can stop reporting without disconnecting. Its old
    // values must not continue to appear in widgets or recorded samples.
    QVERIFY(QMetaObject::invokeMethod(&running.m_wheelIdle, "timeout", Qt::DirectConnection));
    QCOMPARE(running.speed(), -1.0);
    QCOMPARE(running.cadence(), -1.0);
    QCOMPARE(running.stride(), -1.0);
    QVERIFY(!running.hasDistance());
    running.updateMeasurement(QByteArray::fromHex("078003b49600d2040000"));
    running.setState(CyclingSensor::Connected);
    running.fail(QStringLiteral("The sensor disconnected."));
    QCOMPARE(running.state(), CyclingSensor::Idle);
    QCOMPARE(running.error(), QStringLiteral("The sensor disconnected."));
    QCOMPARE(running.speed(), -1.0);
    QVERIFY(!running.hasDistance());
    QCOMPARE(running.savedAddress(), QStringLiteral("01:23:45:67:89:AD"));
    CyclingSensor reopened(settings, CyclingSensor::Running);
    QCOMPARE(reopened.savedAddress(), running.savedAddress());
    running.disconnectDevice();
    QVERIFY(!running.hasDistance());
    running.forgetDevice();
    QVERIFY(settings.contains(cyclingKey));
    QVERIFY(!settings.contains(runningKey));
}

void MapViewTest::cyclingPowerMeasurements()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("sensors.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("plugins/osmand.antplus/powerSensor");
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AF")},
                                      {QStringLiteral("name"), QStringLiteral("Power meter")}});
    CyclingSensor power(settings, CyclingSensor::Power);
    QVERIFY(power.powerService());
    QCOMPARE(power.savedAddress(), QStringLiteral("01:23:45:67:89:AF"));
    QVERIFY(!power.hasPower());
    power.updateMeasurement(QByteArray::fromHex("0000fa00"));
    QVERIFY(power.hasPower());
    QCOMPARE(power.power(), 250);
    power.updateMeasurement(QByteArray::fromHex("0000"));
    QCOMPARE(power.power(), 250);
    power.updateMeasurement(QByteArray::fromHex("fffff6ff010203"));
    QCOMPARE(power.power(), -10);
    QVERIFY(QMetaObject::invokeMethod(&power.m_wheelIdle, "timeout", Qt::DirectConnection));
    QVERIFY(!power.hasPower());
    power.updateMeasurement(QByteArray::fromHex("00000000"));
    QVERIFY(power.hasPower());
    QCOMPARE(power.power(), 0);
    power.setState(CyclingSensor::Connected);
    power.fail(QStringLiteral("Disconnected"));
    QVERIFY(!power.hasPower());
    QCOMPARE(power.error(), QStringLiteral("Disconnected"));
    CyclingSensor reopened(settings, CyclingSensor::Power);
    QCOMPARE(reopened.savedAddress(), power.savedAddress());
    reopened.forgetDevice();
    QVERIFY(!settings.contains(key));
}

void MapViewTest::cyclingSensorMeasurements()
{
    const auto temp = [](const char *hex) { return decodeBleTemperature(QByteArray::fromHex(hex)); };
    // Every incomplete prefix of the mandatory flags and FLOAT is invalid.
    const QByteArray completeTemperature = QByteArray::fromHex("006f0100ff");
    for (qsizetype length = 0; length < completeTemperature.size(); ++length)
        QVERIFY2(!decodeBleTemperature(QByteArrayView(completeTemperature.constData(), length)),
                 qPrintable(QStringLiteral("accepted temperature packet length %1").arg(length)));
    QVERIFY(decodeBleTemperature(completeTemperature).has_value());
    QVERIFY(!temp("00010000"));
    QVERIFY(qAbs(temp("006f0100ff").value() - 36.7) < 1e-9);
    QVERIFY(qAbs(temp("0085ffffff").value() + 12.3) < 1e-9);
    QCOMPARE(temp("0001000002").value(), 100.0);
    QVERIFY(qAbs(temp("01800300ff").value() - 32.0) < 1e-9);
    QVERIFY(!temp("0201000000"));
    QVERIFY(!temp("0401000000"));
    // A timestamp alone must contain all seven bytes.
    QVERIFY(!temp("0201000000e80701010000"));
    QCOMPARE(temp("0201000000e8070101000000").value(), 1.0);
    // Both optional fields require the type byte after the complete timestamp.
    QVERIFY(!temp("0601000000e8070101000000"));
    QVERIFY(temp("0601000000e807010100000001").has_value());
    QVERIFY(!temp("00feff7f00"));
    QVERIFY(!temp("00ffff7f00"));
    QVERIFY(!temp("0000008000"));
    QVERIFY(!temp("0001008000"));
    QVERIFY(!temp("0002008000"));
    // Both finite neighbours of the reserved mantissa range remain valid.
    QCOMPARE(temp("00fdff7f00").value(), 8388605.0);
    QCOMPARE(temp("0003008000").value(), -8388605.0);
    QTemporaryDir temperatureDirectory;
    QVERIFY(temperatureDirectory.isValid());
    const auto temperatureFile = temperatureDirectory.filePath(QStringLiteral("temp.ini"));
    const auto address = QStringLiteral("01:23:45:67:89:AE");
    {
        QSettings settings(temperatureFile, QSettings::IniFormat);
        settings.setValue(QStringLiteral("plugins/osmand.antplus/temperatureSensor"),
                          QVariantMap{{QStringLiteral("address"), address},
                                      {QStringLiteral("name"), QStringLiteral("Thermometer")}});
        CyclingSensor thermometer(settings, CyclingSensor::Temperature);
        using Characteristic = QLowEnergyCharacteristic;
        QCOMPARE(thermometer.subscriptionValue(Characteristic::Indicate), Characteristic::CCCDEnableIndication);
        QVERIFY(thermometer.subscriptionValue(Characteristic::Notify).isEmpty());
        QVERIFY(!thermometer.subscriptionConfirmed(true, Characteristic::CCCDEnableIndication));
        thermometer.setState(CyclingSensor::Connecting);
        QVERIFY(!thermometer.subscriptionConfirmed(false, Characteristic::CCCDEnableIndication));
        QVERIFY(!thermometer.subscriptionConfirmed(true, Characteristic::CCCDEnableNotification));
        QVERIFY(thermometer.subscriptionConfirmed(true, Characteristic::CCCDEnableIndication));
        QSignalSpy changed(&thermometer, &CyclingSensor::readingChanged);
        thermometer.updateMeasurement(QByteArray::fromHex("006f0100ff"));
        QCOMPARE(changed.count(), 1);
        QVERIFY(thermometer.hasTemperature());
        for (qsizetype length = 0; length < completeTemperature.size(); ++length) {
            thermometer.updateMeasurement(completeTemperature.left(length));
            QCOMPARE(changed.count(), 1);
            QVERIFY(qAbs(thermometer.temperature() - 36.7) < 1e-9);
        }
        // All five IEEE-11073 unavailable mantissas leave the last reading intact.
        for (const auto *packet : {"00feff7f00", "00ffff7f00", "0000008000",
                                   "0001008000", "0002008000"}) {
            thermometer.updateMeasurement(QByteArray::fromHex(packet));
            QCOMPARE(changed.count(), 1);
            QVERIFY(qAbs(thermometer.temperature() - 36.7) < 1e-9);
        }
        thermometer.updateMeasurement(QByteArray::fromHex("0003008000"));
        QCOMPARE(changed.count(), 2);
        QCOMPARE(thermometer.temperature(), -8388605.0);
        thermometer.disconnectDevice();
        QVERIFY(!thermometer.hasTemperature());
        QCOMPARE(thermometer.savedAddress(), address);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        for (auto service : {CyclingSensor::Cycling, CyclingSensor::Running, CyclingSensor::Power}) {
            CyclingSensor other(settings, service);
            QCOMPARE(other.subscriptionValue(Characteristic::Notify), Characteristic::CCCDEnableNotification);
            QVERIFY(other.subscriptionValue(Characteristic::Indicate).isEmpty());
        }
    }
    {
        QSettings settings(temperatureFile, QSettings::IniFormat);
        CyclingSensor reopened(settings, CyclingSensor::Temperature);
        QCOMPARE(reopened.savedAddress(), address);
        QCOMPARE(reopened.savedName(), QStringLiteral("Thermometer"));
        QVERIFY(!reopened.hasTemperature());
        reopened.forgetDevice();
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(temperatureFile, QSettings::IniFormat);
        CyclingSensor forgotten(settings, CyclingSensor::Temperature);
        QVERIFY(forgotten.savedAddress().isEmpty());
    }
    const auto decode = [](const char *hex) { return CyclingMeasurement::decode(QByteArray::fromHex(hex)); };
    QVERIFY(!decode(""));
    QVERIFY(!decode("01"));
    QVERIFY(!decode("00"));
    const auto extendedCrank = decode("820100000400");
    QVERIFY(extendedCrank && extendedCrank->crank && !extendedCrank->wheel);
    QCOMPARE(extendedCrank->crank->revolutions, 1U);
    QCOMPARE(extendedCrank->crank->time, 1024);
    QVERIFY(decode("020100000400"));
    QVERIFY(!decode("800000"));
    QVERIFY(!decode("830100000001000100"));
    const auto extendedBoth = decode("83feffffff00fcfeff00fcabcd");
    QVERIFY(extendedBoth && extendedBoth->wheel && extendedBoth->crank);
    QCOMPARE(extendedBoth->wheel->revolutions, 0xfffffffeU);
    QCOMPARE(extendedBoth->crank->revolutions, 65534U);
    QVERIFY(!decode("030100000001000100"));
    auto packet = decode("03feffffff00fcfeff00fc");
    QVERIFY(packet && packet->wheel && packet->crank);
    CyclingMeasurement decoder;
    auto reading = decoder.update(*packet, 2.086);
    QVERIFY(!reading.speedMetresPerSecond);
    QVERIFY(!reading.cadenceRpm);
    packet = decode("0300000000000000000000");
    QVERIFY(packet);
    reading = decoder.update(*packet, 2.086);
    QVERIFY(reading.speedMetresPerSecond);
    QCOMPARE(*reading.speedMetresPerSecond, 4.172);
    QCOMPARE(*reading.cadenceRpm, 120.0);
    QCOMPARE(reading.distanceMetres, 4.172);
    reading = decoder.update(*packet, 2.086);
    QVERIFY(!reading.speedMetresPerSecond && !reading.cadenceRpm);
    QCOMPARE(reading.distanceMetres, 4.172);
    const auto resetPacket = decode("03feffffff0004feff0004");
    QVERIFY(resetPacket);
    reading = decoder.update(*resetPacket, 2.086);
    QVERIFY(!reading.speedMetresPerSecond && !reading.cadenceRpm);
    QCOMPARE(reading.distanceMetres, 4.172);

    // Both CSC event-time and revolution counters wrap independently.
    decoder.reset();
    const auto nearWrap = decode("03feffffff00fffeff00ff");
    const auto acrossWrap = decode("0301000000000701000007");
    QVERIFY(nearWrap && acrossWrap);
    decoder.update(*nearWrap, 2.0);
    reading = decoder.update(*acrossWrap, 2.0);
    QCOMPARE(reading.distanceMetres, 6.0);
    QCOMPARE(*reading.speedMetresPerSecond, 3.0);
    QCOMPARE(*reading.cadenceRpm, 90.0);

    // A wheel counter reset must not be interpreted as a huge rollover, and
    // must not discard an independently advancing crank measurement.
    const auto wheelResetCrankAdvance = decode("0300000000000b0200000b");
    QVERIFY(wheelResetCrankAdvance);
    reading = decoder.update(*wheelResetCrankAdvance, 2.0);
    QVERIFY(!reading.speedMetresPerSecond);
    QCOMPARE(*reading.cadenceRpm, 60.0);
    QCOMPARE(reading.distanceMetres, 6.0);

    // Zero elapsed event time yields no rate; the next valid event establishes
    // a fresh baseline rather than dividing by zero or accumulating distance.
    const auto sameWheelTime = decode("0301000000000b0300000b");
    QVERIFY(sameWheelTime);
    reading = decoder.update(*sameWheelTime, 2.0);
    QVERIFY(!reading.speedMetresPerSecond && !reading.cadenceRpm);
    QCOMPARE(reading.distanceMetres, 6.0);
    const auto afterBadTiming = decode("0302000000000f0400000f");
    QVERIFY(afterBadTiming);
    reading = decoder.update(*afterBadTiming, 2.0);
    QCOMPARE(*reading.speedMetresPerSecond, 2.0);
    QCOMPARE(*reading.cadenceRpm, 60.0);
    QCOMPARE(reading.distanceMetres, 8.0);

    QVERIFY(decode("0201000004")->crank);
    QVERIFY(!decode("02010000"));
    decoder.reset();
    reading = decoder.update(*packet, 2.086);
    QVERIFY(!reading.speedMetresPerSecond);
    QCOMPARE(reading.distanceMetres, 0.0);
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("cycling.ini")), QSettings::IniFormat);
    CyclingSensor sensor(settings);
    QCOMPARE(sensor.wheelCircumference(), 2.086);
    sensor.setWheelCircumference(2.2);
    sensor.setWheelCircumference(-1);
    CyclingSensor reopened(settings);
    QCOMPARE(reopened.wheelCircumference(), 2.2);
    const auto key = QStringLiteral("plugins/osmand.antplus/cyclingSensor");
    const auto addressA = QStringLiteral("01:23:45:67:89:AC");
    const auto addressB = QStringLiteral("01:23:45:67:89:AD");
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), addressA}});
    CyclingSensor first(settings);
    QCOMPARE(first.wheelCircumference(), 2.2);
    first.setWheelCircumference(2.4);
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), addressB}});
    CyclingSensor second(settings);
    QCOMPARE(second.wheelCircumference(), 2.2);
    second.setWheelCircumference(1.9);
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), addressA}});
    CyclingSensor firstAgain(settings);
    QCOMPARE(firstAgain.wheelCircumference(), 2.4);
    firstAgain.forgetDevice();
    QCOMPARE(firstAgain.wheelCircumference(), 2.2);
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), addressB}});
    CyclingSensor secondAgain(settings);
    QCOMPARE(secondAgain.wheelCircumference(), 1.9);
    reopened.scan();
    QCOMPARE(reopened.state(), CyclingSensor::Idle);
}

void MapViewTest::appliesExternalHeartRatePreferences()
{
    const auto decode = [](const char *hex) {
        return HeartRateSensor::decodeMeasurement(QByteArray::fromHex(hex));
    };
    QCOMPARE(decode("0048").value_or(0), 72);
    QCOMPARE(decode("072c01").value_or(0), 300);
    QCOMPARE(decode("16500100").value_or(0), 80);
    for (const auto *packet : {"", "00", "0148", "0448", "0000"})
        QVERIFY(!decode(packet));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("plugins/osmand.antplus/heartRateSensor");
    const auto address = QStringLiteral("01:23:45:67:89:AB");
    settings.setValue(key, QVariantMap{{QStringLiteral("address"), address}, {QStringLiteral("name"), "Chest strap"}});
    ApplicationProfiles profiles(settings);
    HeartRateSensor sensor(settings, profiles);
    QCOMPARE(sensor.savedAddress(), address);
    QCOMPARE(sensor.savedName(), QStringLiteral("Chest strap"));
    QVERIFY(!sensor.enabled());
    sensor.scan();
    QCOMPARE(sensor.state(), HeartRateSensor::Idle);
    QVERIFY(sensor.saveWithTrack());
    sensor.setSaveWithTrack(false);
    QVERIFY(sensor.saveSpeedWithTrack());
    QVERIFY(sensor.saveCadenceWithTrack());
    sensor.setSaveSpeedWithTrack(false);
    sensor.setSaveCadenceWithTrack(false);
    const auto originalProfile = profiles.active();
    profiles.setActive(originalProfile == QLatin1String("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QVERIFY(sensor.saveWithTrack());
    QVERIFY(sensor.saveSpeedWithTrack());
    QVERIFY(sensor.saveCadenceWithTrack());
    profiles.setActive(originalProfile);
    QVERIFY(!sensor.saveWithTrack());
    QVERIFY(!sensor.saveSpeedWithTrack());
    QVERIFY(!sensor.saveCadenceWithTrack());
    QVERIFY(!sensor.recordingHeartRate());
    HeartRateSensor reopened(settings, profiles);
    QCOMPARE(reopened.savedAddress(), address);
    QVERIFY(!reopened.saveWithTrack());
    QVERIFY(!reopened.saveSpeedWithTrack());
    QVERIFY(!reopened.saveCadenceWithTrack());
    reopened.forgetDevice();
    QVERIFY(reopened.savedAddress().isEmpty());
    QVERIFY(!settings.contains(key));
}

void MapViewTest::recoversHeartRateInRecordedGpx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto db = directory.filePath(QStringLiteral("recording.sqlite"));
    const auto epoch = QDateTime::currentDateTimeUtc().addSecs(-120);
    {
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-sensor-test"));
        legacy.setDatabaseName(db);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
            " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL,"
            " speed REAL, name TEXT NOT NULL, stem TEXT NOT NULL)")));
        query.prepare(QStringLiteral(
            "INSERT INTO fixes VALUES (?, 0, 56.9, 24.15, NULL, 5, NULL, 'Old track', 'old-track')"));
        query.addBindValue(epoch.toMSecsSinceEpoch());
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-sensor-test"));

    const auto path = directory.filePath(QStringLiteral("tracks"));
    {
        Tracks tracks(path);
        auto *source = new TestPositionSource;
        source->epoch = epoch;
        MapLocation location(source);
        std::optional<int> rate = 72;
        QSettings settings(directory.filePath(QStringLiteral("recording-settings.ini")), QSettings::IniFormat);
        CyclingSensor running(settings, CyclingSensor::Running);
        running.setState(CyclingSensor::Connected);
        running.updateMeasurement(QByteArray::fromHex("020004507b040000"));
        ApplicationProfiles profiles(settings);
        HeartRateSensor preferences(settings, profiles);
        CyclingSensor cycling(settings);
        const auto motion = [&] {
            return RecordingSensors::motion(profiles.routingProfile(), preferences, cycling, running);
        };
        preferences.setSaveSpeedWithTrack(false);
        const auto cadenceOnly = motion();
        QVERIFY(!cadenceOnly.speed && !cadenceOnly.distance && cadenceOnly.cadence);
        preferences.setSaveSpeedWithTrack(true);
        TrackRecorder recorder(tracks, location, db, nullptr, nullptr, [&] { return rate; }, motion);
        QCOMPARE(recorder.pointCount(), 1);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QVERIFY(recorder.setOptions(0, 0, 50, 0));
        recorder.start();
        source->report(QPointF(24.159547, 56.92607), 1);
        rate = 92;
        running.updateMeasurement(QByteArray::fromHex("0200005a00000000"));
        source->report(QPointF(24.1600, 56.9262), 8);
        rate.reset();
        running.fail(QStringLiteral("The sensor disconnected."));
        source->report(QPointF(24.1612, 56.92632), 15);
        QCOMPARE(recorder.pointCount(), 4);
    }

    Tracks tracks(path);
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, db);
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    QCOMPARE(recorder.pointCount(), 4);
    QVERIFY2(recorder.finish(), qPrintable(recorder.error()));
    QCOMPARE(tracks.rowCount(), 1);
    QFile gpx(QDir(path).filePath(tracks.fileName(0)));
    QVERIFY(gpx.open(QIODevice::ReadOnly));
    const auto xml = gpx.readAll();
    QCOMPARE(xml.count("<gpxtpx:TrackPointExtension>"), 2);
    QVERIFY(xml.contains("<gpxtpx:hr>72</gpxtpx:hr>"));
    QVERIFY(xml.contains("<gpxtpx:hr>92</gpxtpx:hr>"));
    QVERIFY(xml.contains("<gpxtpx:cad>80</gpxtpx:cad>"));
    QVERIFY(xml.contains("<gpxtpx:cad>90</gpxtpx:cad>"));
    QVERIFY(xml.contains("<osmand:speed_sensor>4</osmand:speed_sensor>"));
    QVERIFY(xml.contains("<osmand:speed_sensor>0</osmand:speed_sensor>"));
    QVERIFY(xml.contains("<osmand:bike_distance_sensor>114.7</osmand:bike_distance_sensor>"));
    QVERIFY(xml.contains("<osmand:bike_distance_sensor>0</osmand:bike_distance_sensor>"));
    QCOMPARE(xml.count("<osmand:bike_distance_sensor>"), 2);
    QCOMPARE(xml.count("<osmand:speed_sensor>"), 2);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("avgHeartRate")).toDouble(), 82.0);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("maxHeartRate")).toDouble(), 92.0);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("avgCadence")).toDouble(), 85.0);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("avgSensorSpeed")).toDouble(), 4.0);
}

void MapViewTest::configuresHeartRateSensorWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto pluginId = QStringLiteral("osmand.antplus");
    const auto deviceKey = QStringLiteral("plugins/osmand.antplus/heartRateSensor");
    const auto cyclingKey = QStringLiteral("plugins/osmand.antplus/cyclingSensor");
    const auto runningKey = QStringLiteral("plugins/osmand.antplus/runningSensor");
    const auto powerKey = QStringLiteral("plugins/osmand.antplus/powerSensor");
    const auto temperatureKey = QStringLiteral("plugins/osmand.antplus/temperatureSensor");
    settings.setValue(deviceKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AB")},
                                            {QStringLiteral("name"), QStringLiteral("Chest strap")}});
    settings.setValue(cyclingKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AC")},
                                             {QStringLiteral("name"), QStringLiteral("Wheel sensor")}});
    settings.setValue(runningKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AD")},
                                              {QStringLiteral("name"), QStringLiteral("Foot pod")}});
    settings.setValue(powerKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AF")},
                                            {QStringLiteral("name"), QStringLiteral("Power meter")}});
    settings.setValue(temperatureKey, QVariantMap{{QStringLiteral("address"), QStringLiteral("01:23:45:67:89:AE")},
                                                  {QStringLiteral("name"), QStringLiteral("Thermometer")}});
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    HeartRateSensor sensor(settings, profiles);
    CyclingSensor cyclingSensor(settings);
    CyclingSensor runningSensor(settings, CyclingSensor::Running);
    CyclingSensor powerSensor(settings, CyclingSensor::Power);
    CyclingSensor temperatureSensor(settings, CyclingSensor::Temperature);
    AntHeartRateSensor antSensor([](const std::atomic_bool &, int, const AntHeartRateSensor::Sample &) {
        return QStringLiteral("No ANT+ adapter in the test fixture.");
    });

    {
        QQmlApplicationEngine fallbackEngine;
        auto *fallbackWindow = loadMainWindow(fallbackEngine, {
            {QStringLiteral("antHeartRateSensor"), QVariant::fromValue(&antSensor)},
            {QStringLiteral("cyclingSensor"), QVariant::fromValue(&cyclingSensor)},
            {QStringLiteral("runningSensor"), QVariant::fromValue(&runningSensor)},
            {QStringLiteral("powerSensor"), QVariant::fromValue(&powerSensor)},
            {QStringLiteral("temperatureSensor"), QVariant::fromValue(&temperatureSensor)},
            {QStringLiteral("heartRateSensor"), QVariant::fromValue(&sensor)},
        });
        QVERIFY(fallbackWindow);
        QVERIFY(fallbackWindow->property("plugins").isNull());
        QVERIFY(fallbackWindow->property("heartRateActive").toBool());
        auto *fallbackAction = fallbackWindow->findChild<QObject *>(
            QStringLiteral("heartRateSensorAction"));
        QVERIFY(fallbackAction && fallbackAction->property("visible").toBool());
        QVERIFY(sensor.enabled() && antSensor.enabled() && cyclingSensor.enabled()
                && runningSensor.enabled() && powerSensor.enabled() && temperatureSensor.enabled());
    }

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("antHeartRateSensor"), QVariant::fromValue(&antSensor)},
                                           {QStringLiteral("cyclingSensor"), QVariant::fromValue(&cyclingSensor)},
                                           {QStringLiteral("runningSensor"), QVariant::fromValue(&runningSensor)},
                                           {QStringLiteral("powerSensor"), QVariant::fromValue(&powerSensor)},
                                           {QStringLiteral("temperatureSensor"), QVariant::fromValue(&temperatureSensor)},
                                           {QStringLiteral("heartRateSensor"), QVariant::fromValue(&sensor)}});
    QVERIFY(window);
    QVERIFY(window->metaObject()->indexOfProperty("heartRateActive") >= 0);
    QVERIFY(!window->property("heartRateActive").toBool());
    auto *action = window->findChild<QObject *>(QStringLiteral("heartRateSensorAction"));
    QVERIFY(action);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(!sensor.enabled());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("heartRateActive").toBool());
    QTRY_VERIFY(sensor.enabled());
    QTRY_VERIFY(antSensor.enabled());
    QTRY_VERIFY(cyclingSensor.enabled());
    QTRY_VERIFY(runningSensor.enabled());
    QTRY_VERIFY(powerSensor.enabled());
    QTRY_VERIFY(temperatureSensor.enabled());
    QVERIFY(action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!window->property("heartRateActive").toBool());
    QTRY_VERIFY(!sensor.enabled() && !antSensor.enabled() && !cyclingSensor.enabled()
                && !runningSensor.enabled() && !powerSensor.enabled() && !temperatureSensor.enabled());
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(window->property("heartRateActive").toBool());
    QTRY_VERIFY(sensor.enabled() && antSensor.enabled() && cyclingSensor.enabled()
                && runningSensor.enabled() && powerSensor.enabled() && temperatureSensor.enabled());
    QTRY_VERIFY(action->property("visible").toBool());
    auto *touch = QTest::createTouchDevice();
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QTRY_VERIFY(menu && menu->isVisible() && menu->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, menu));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *sensorRow = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-heartRateSensorAction"));
    QVERIFY(sensorRow);
    auto *scroll = sensorRow->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, sensorRow, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(sensorRow->isVisible() && sensorRow->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, sensorRow));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(layersReady(window));

    const auto tap = [window, touch](const QString &name) {
        const auto ready = [&]() -> QQuickItem * {
            auto *item = sceneItem(window->contentItem(), name);
            return item && item->isVisible() && item->isEnabled() ? item : nullptr;
        };
        if (!QTest::qWaitFor([&] { return ready() != nullptr; }) || window->grabWindow().isNull())
            return false;
        return CheckedTouch::tapControl(window, touch, ready());
    };
    QVERIFY(tap(QStringLiteral("saveHeartRateWithTrack")));
    QTRY_VERIFY(!sensor.saveWithTrack());
    saveScreenshot(window, QStringLiteral("phone-external-sensors.png"));
    sensor.failConnection(QStringLiteral("Heart-rate sensor disconnected"));
    auto *heartError = sceneItem(window->contentItem(), QStringLiteral("heartRateSensorError"));
    QTRY_VERIFY(heartError && heartError->isVisible());
    auto *heartAccessible = QAccessible::queryAccessibleInterface(heartError);
    QVERIFY(heartAccessible);
    QCOMPARE(heartAccessible->role(), QAccessible::AlertMessage);
    QCOMPARE(heartAccessible->text(QAccessible::Name), sensor.error());
    QCOMPARE(sensor.error(), QStringLiteral("Heart-rate sensor disconnected"));
    QVERIFY(tap(QStringLiteral("forgetHeartRateSensor")));
    QTRY_VERIFY(sensor.savedAddress().isEmpty());
    QTRY_VERIFY(sensor.error().isEmpty());
    QTRY_VERIFY(!heartError->isVisible());
    QVERIFY(!settings.contains(deviceKey));
    auto *page = window->findChild<QObject *>(QStringLiteral("heartRateSensorPage"));
    QVERIFY(page);
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    const auto reveal = [window, flickable](const QString &name) {
        window->grabWindow();
        auto *button = sceneItem(window->contentItem(), name);
        if (!button)
            return false;
        const qreal origin = flickable->property("originY").toReal();
        const qreal overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const qreal target = button->mapToItem(flickable->property("contentItem").value<QQuickItem *>(),
                                               QPointF(0, button->height() / 2)).y();
        return flickable->setProperty("contentY", qBound(origin, target - flickable->height() / 2, origin + overflow));
    };
    QVERIFY(reveal(QStringLiteral("listenForAntHeartRate")));
    QVERIFY(tap(QStringLiteral("listenForAntHeartRate")));
    QTRY_COMPARE(antSensor.error(), QStringLiteral("No ANT+ adapter in the test fixture."));
    const auto verifyError = [window](const QString &name, const QString &message) {
        auto *error = sceneItem(window->contentItem(), name);
        QTRY_VERIFY(error && error->isVisible());
        auto *accessible = QAccessible::queryAccessibleInterface(error);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::AlertMessage);
        QCOMPARE(accessible->text(QAccessible::Name), message);
    };
    verifyError(QStringLiteral("antHeartRateError"), antSensor.error());
    if (QTest::currentTestFailed()) return;
    QVERIFY(!antSensor.running());
    QVERIFY(!antSensor.recordingHeartRate());
    saveScreenshot(window, QStringLiteral("phone-ant-heart-rate.png"));
    QVERIFY(reveal(QStringLiteral("forgetRunningSensor")));
    runningSensor.setState(CyclingSensor::Connected);
    runningSensor.updateMeasurement(QByteArray::fromHex("078003b49600d2040000"));
    const auto *runningStatus = sceneItem(window->contentItem(), QStringLiteral("runningSensorStatus"));
    QVERIFY(runningStatus);
    QTRY_VERIFY(runningStatus->property("text").toString().contains(QStringLiteral("180 steps/min")));
    saveScreenshot(window, QStringLiteral("phone-running-sensor.png"));
    runningSensor.fail(QStringLiteral("Running sensor disconnected"));
    verifyError(QStringLiteral("runningSensorError"), runningSensor.error());
    if (QTest::currentTestFailed()) return;
    QVERIFY(tap(QStringLiteral("forgetRunningSensor")));
    QTRY_VERIFY(runningSensor.savedAddress().isEmpty());
    QTRY_VERIFY(runningSensor.error().isEmpty());
    QVERIFY(!settings.contains(runningKey));
    QVERIFY(settings.contains(cyclingKey));
    QVERIFY(reveal(QStringLiteral("forgetCyclingSensor")));
    cyclingSensor.fail(QStringLiteral("Cycling sensor disconnected"));
    verifyError(QStringLiteral("cyclingSensorError"), cyclingSensor.error());
    if (QTest::currentTestFailed()) return;
    QVERIFY(tap(QStringLiteral("forgetCyclingSensor")));
    QTRY_VERIFY(cyclingSensor.savedAddress().isEmpty());
    QTRY_VERIFY(cyclingSensor.error().isEmpty());
    QVERIFY(!settings.contains(cyclingKey));
    saveScreenshot(window, QStringLiteral("phone-cycling-sensor.png"));
    QVERIFY(reveal(QStringLiteral("forgetPowerSensor")));
    powerSensor.setState(CyclingSensor::Connected);
    powerSensor.updateMeasurement(QByteArray::fromHex("0000fa00"));
    const auto *powerStatus = sceneItem(window->contentItem(), QStringLiteral("powerSensorStatus"));
    QVERIFY(powerStatus);
    QTRY_COMPARE(powerStatus->property("text").toString(), QStringLiteral("250 W"));
    saveScreenshot(window, QStringLiteral("phone-power-sensor.png"));
    powerSensor.fail(QStringLiteral("Power sensor disconnected"));
    verifyError(QStringLiteral("powerSensorError"), powerSensor.error());
    if (QTest::currentTestFailed()) return;
    QVERIFY(tap(QStringLiteral("forgetPowerSensor")));
    QTRY_VERIFY(powerSensor.savedAddress().isEmpty());
    QVERIFY(!settings.contains(powerKey));
    QVERIFY(reveal(QStringLiteral("forgetTemperatureSensor")));
    temperatureSensor.setState(CyclingSensor::Connected);
    temperatureSensor.updateMeasurement(QByteArray::fromHex("006f0100ff"));
    const auto *temperatureStatus = sceneItem(window->contentItem(), QStringLiteral("temperatureSensorStatus"));
    QVERIFY(temperatureStatus);
    QTRY_VERIFY(temperatureStatus->property("text").toString().contains(QStringLiteral("36.7 °C")));
    saveScreenshot(window, QStringLiteral("phone-temperature-sensor.png"));
    QVERIFY(tap(QStringLiteral("forgetTemperatureSensor")));
    QTRY_VERIFY(temperatureSensor.savedAddress().isEmpty());
    QVERIFY(!temperatureSensor.hasTemperature());
    QVERIFY(!settings.contains(temperatureKey));
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!sensor.enabled());
    QTRY_VERIFY(!antSensor.enabled());
    QTRY_VERIFY(!cyclingSensor.enabled());
    QTRY_VERIFY(!runningSensor.enabled());
    QTRY_VERIFY(!powerSensor.enabled());
    QTRY_VERIFY(!temperatureSensor.enabled());
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(!sensor.recordingHeartRate());
}
