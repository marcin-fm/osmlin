#include "ThermometerTest.h"
#include "sensors/BleTemperatureMeasurement.h"
#include "sensors/CyclingSensor.h"

#include <QLowEnergyCharacteristic>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void ThermometerTest::decodesTemperaturePackets()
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
}

void ThermometerTest::subscribesAndForgetsDevice()
{
    const QByteArray completeTemperature = QByteArray::fromHex("006f0100ff");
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
}
