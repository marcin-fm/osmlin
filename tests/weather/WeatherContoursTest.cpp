#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/WeatherDataConverter.h>

#include "weather/WeatherContours.h"

#include <QtTest>

class WeatherContoursTest : public QObject
{
    Q_OBJECT
private slots:
    void styles_data();
    void styles();
    void conversions_data();
    void conversions();
    void temperatureNativeParity();
    void invalidTokensAndBypass();
};

void WeatherContoursTest::styles_data()
{
    QTest::addColumn<int>("band");
    QTest::addColumn<QString>("unit");
    QTest::addColumn<QString>("key");
    QTest::addColumn<QString>("option");
    QTest::newRow("off") << int(WeatherForecast::Off)
        << QString("°C") << QString("") << QString("");
    QTest::newRow("cloud") << int(WeatherForecast::Clouds)
        << QString("%") << QString("cloud_%") << QString("weatherCloudContours");
    QTest::newRow("temperature") << int(WeatherForecast::Temperature)
        << QString("°F") << QString("temp_F") << QString("weatherTempContours");
    QTest::newRow("pressure") << int(WeatherForecast::Pressure)
        << QString("hPa") << QString("pressure_hPa") << QString("weatherPressureContours");
    QTest::newRow("wind") << int(WeatherForecast::Wind)
        << QString("m/s") << QString("wind_speed_m/s") << QString("weatherWindSpeedContours");
    QTest::newRow("precipitation") << int(WeatherForecast::Precipitation)
        << QString("mm") << QString("precip_mm") << QString("weatherPrecipitationContours");
}

void WeatherContoursTest::styles()
{
    QFETCH(int, band);
    QFETCH(QString, unit);
    QFETCH(QString, key);
    QFETCH(QString, option);
    const auto style = WeatherContours::style(static_cast<WeatherForecast::Band>(band), unit);
    QCOMPARE(style.key, key);
    QCOMPARE(style.option, option);
}

void WeatherContoursTest::conversions_data()
{
    QTest::addColumn<int>("band");
    QTest::addColumn<QString>("unit");
    QTest::addColumn<QString>("internalUnit");
    QTest::addColumn<QString>("input");
    QTest::addColumn<double>("expected");
    QTest::newRow("cloud-no-conversion") << int(WeatherForecast::Clouds)
        << QString("%") << QString("other") << QString("50") << 50.0;
    QTest::newRow("temperature-c-to-f") << int(WeatherForecast::Temperature)
        << QString("°C") << QString("°F") << QString("0") << 32.0;
    QTest::newRow("pressure-hpa-to-pa") << int(WeatherForecast::Pressure)
        << QString("hPa") << QString("Pa") << QString("1000") << 100000.0;
    QTest::newRow("wind-kmh-to-mps") << int(WeatherForecast::Wind)
        << QString("km/h") << QString("m/s") << QString("36") << 10.0;
    QTest::newRow("precipitation-mm-to-rate") << int(WeatherForecast::Precipitation)
        << QString("mm") << QString("kg/(m^2 s)") << QString("36") << 0.01;
    QTest::newRow("precipitation-in-to-rate") << int(WeatherForecast::Precipitation)
        << QString("in") << QString("kg/(m^2 s)") << QString("1") << 0.007055555555555556;
}

void WeatherContoursTest::conversions()
{
    QFETCH(int, band);
    QFETCH(QString, unit);
    QFETCH(QString, internalUnit);
    QFETCH(QString, input);
    QFETCH(double, expected);
    const auto result = WeatherContours::thresholds(static_cast<WeatherForecast::Band>(band),
                                                     input, unit, internalUnit);
    QCOMPARE(result.size(), 1);
    QVERIFY(qAbs(result.first() - expected) < 1e-9);
}

void WeatherContoursTest::temperatureNativeParity()
{
    using Temperature = OsmAnd::WeatherDataConverter::Temperature;
    const auto result = WeatherContours::thresholds(WeatherForecast::Temperature, "32", "°F", "°C");
    QCOMPARE(result.size(), 1);
    // This checks native delegation, not physical correctness of its reverse conversion.
    QCOMPARE(result.first(), Temperature(Temperature::Unit::F, 32).toUnit(Temperature::Unit::C));
}

void WeatherContoursTest::invalidTokensAndBypass()
{
    QCOMPARE(WeatherContours::thresholds(WeatherForecast::Pressure, "bad, 2,,3x,-1.5,",
                                          "hPa", "Pa"), (QList<double>{200.0, -150.0}));
    QCOMPARE(WeatherContours::thresholds(WeatherForecast::Temperature, "32,0", "°F", "°F"),
             (QList<double>{32.0, 0.0}));
    QVERIFY(WeatherContours::thresholds(WeatherForecast::Off, "1", "mm", "mm").isEmpty());
    QVERIFY(WeatherContours::thresholds(WeatherForecast::Wind, ",oops,", "m/s", "m/s").isEmpty());
}

QTEST_APPLESS_MAIN(WeatherContoursTest)
#include "WeatherContoursTest.moc"
