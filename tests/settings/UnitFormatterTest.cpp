#include "settings/UnitFormatter.h"

#include <QLocale>
#include <QtTest>

class UnitFormatterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void roundsDistancesForRulerUnits();
    void formatsDistancesAndAltitude();
    void formatsSpeedsAndAzimuths();

private:
    QLocale m_previousLocale;
};

void UnitFormatterTest::initTestCase()
{
    m_previousLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
}

void UnitFormatterTest::cleanupTestCase()
{
    QLocale::setDefault(m_previousLocale);
}

void UnitFormatterTest::roundsDistancesForRulerUnits()
{
    QCOMPARE(UnitFormatter::roundedDistance(999, UnitFormatter::KilometersMeters), 500.0);
    QCOMPARE(UnitFormatter::roundedDistance(1000, UnitFormatter::KilometersMeters), 1000.0);
    QCOMPARE(UnitFormatter::roundedDistance(1800, UnitFormatter::NauticalMeters), 1000.0);
    QCOMPARE(UnitFormatter::roundedDistance(1800, UnitFormatter::NauticalFeet), 1524.0);
    QCOMPARE(UnitFormatter::roundedDistance(1900, UnitFormatter::NauticalFeet), 1852.0);
    for (const auto unit : {UnitFormatter::MilesMeters, UnitFormatter::MilesFeet, UnitFormatter::MilesYards}) {
        QCOMPARE(UnitFormatter::roundedDistance(600, unit), 402.336);
        QCOMPARE(UnitFormatter::roundedDistance(1100, unit), 804.672);
    }
}

void UnitFormatterTest::formatsDistancesAndAltitude()
{
    QCOMPARE(UnitFormatter::distance(999, UnitFormatter::KilometersMeters), QStringLiteral("999 m"));
    QCOMPARE(UnitFormatter::distance(1250, UnitFormatter::KilometersMeters), QStringLiteral("1.25 km"));
    QCOMPARE(UnitFormatter::distance(10'240, UnitFormatter::KilometersMeters), QStringLiteral("10.2 km"));
    QCOMPARE(UnitFormatter::distance(100, UnitFormatter::MilesFeet), QStringLiteral("328 ft"));
    QCOMPARE(UnitFormatter::distance(100, UnitFormatter::MilesYards), QStringLiteral("109 yd"));
    QCOMPARE(UnitFormatter::distance(410, UnitFormatter::MilesFeet), QStringLiteral("0.25 mi"));
    QCOMPARE(UnitFormatter::distance(1852, UnitFormatter::NauticalFeet), QStringLiteral("1.00 nm"));
    QCOMPARE(UnitFormatter::altitudeRange(-100, 100, UnitFormatter::Feet), QStringLiteral("-328–328 ft"));
    QCOMPARE(UnitFormatter::altitude(-35, UnitFormatter::Feet), QStringLiteral("-115 ft"));
    QVERIFY(UnitFormatter::distance(-1, UnitFormatter::MilesFeet).isEmpty());
    QVERIFY(UnitFormatter::altitudeRange(100, -100, UnitFormatter::Feet).isEmpty());
}

void UnitFormatterTest::formatsSpeedsAndAzimuths()
{
    QCOMPARE(UnitFormatter::speed(2.5, UnitFormatter::KilometersPerHour, false), QStringLiteral("9.0 km/h"));
    QCOMPARE(UnitFormatter::speed(2.5, UnitFormatter::MinutesPerKilometer, false), QStringLiteral("6:40 min/km"));
    QCOMPARE(UnitFormatter::speed(0, UnitFormatter::MinutesPerMile, false), QStringLiteral("– min/mi"));
    QCOMPARE(UnitFormatter::speedLimit(10, UnitFormatter::MinutesPerMile, true), QStringLiteral("22 mph"));
    QCOMPARE(UnitFormatter::azimuth(-90, UnitFormatter::SignedDegrees), QStringLiteral("-90°"));
    QCOMPARE(UnitFormatter::azimuth(-90, UnitFormatter::CompassDegrees), QStringLiteral("270°"));
    QCOMPARE(UnitFormatter::azimuth(359.6, UnitFormatter::CompassDegrees), QStringLiteral("0°"));
    QCOMPARE(UnitFormatter::azimuth(180, UnitFormatter::Mils), QStringLiteral("3200 mil"));
    QVERIFY(UnitFormatter::speed(-1, UnitFormatter::KilometersPerHour, false).isEmpty());
}

QTEST_APPLESS_MAIN(UnitFormatterTest)

#include "UnitFormatterTest.moc"
