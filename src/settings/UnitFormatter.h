#pragma once

#include <QList>
#include <QObject>
#include <QtQmlIntegration>

class UnitFormatter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    enum DistanceUnit { KilometersMeters, MilesFeet, MilesMeters, MilesYards, NauticalMeters, NauticalFeet };
    Q_ENUM(DistanceUnit)
    enum SpeedUnit { KilometersPerHour, MilesPerHour, MetersPerSecond, MinutesPerMile, MinutesPerKilometer, Knots };
    Q_ENUM(SpeedUnit)
    enum AltitudeUnit { Meters, Feet };
    Q_ENUM(AltitudeUnit)
    enum AngleUnit { SignedDegrees, CompassDegrees, Mils };
    Q_ENUM(AngleUnit)

    Q_INVOKABLE static QString distance(double meters, DistanceUnit unit);
    Q_INVOKABLE static double roundedDistance(double meters, DistanceUnit unit);
    Q_INVOKABLE static QList<double> trackDistanceIntervals(DistanceUnit unit);
    Q_INVOKABLE static QString altitude(double meters, AltitudeUnit unit);
    Q_INVOKABLE static QString altitudeRange(double lowMeters, double highMeters, AltitudeUnit unit);
    Q_INVOKABLE static QString digitalDuration(qint64 seconds);
    Q_INVOKABLE static QString dataSize(qint64 bytes);
    Q_INVOKABLE static QString azimuth(double degrees, AngleUnit unit);
    Q_INVOKABLE static QString speed(double metersPerSecond, SpeedUnit unit, bool fastProfile);
    static QString speedLimit(double metersPerSecond, SpeedUnit unit, bool withUnit);
};
