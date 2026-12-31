#include "ApplicationProfiles.h"
#include "search/CoordinateFormats.h"
#include "search/ProjectedCoordinates.h"

#include <QLocale>
#include <QSettings>

QString ApplicationProfiles::unitKey(const QString &setting) const
{
    return QStringLiteral("units/%1/%2").arg(m_active, setting);
}

QStringList ApplicationProfiles::coordinateFormatIds() const
{
    return CoordinateFormats::sanitize(m_settings.value(unitKey(QStringLiteral("coordinateFormats"))).toStringList());
}

QVariantList ApplicationProfiles::coordinateFormatChoices() const
{
    return CoordinateFormats::choices();
}

void ApplicationProfiles::setCoordinateFormatIds(const QStringList &ids)
{
    const auto sanitized = CoordinateFormats::sanitize(ids);
    if (sanitized == coordinateFormatIds())
        return;
    m_settings.setValue(unitKey(QStringLiteral("coordinateFormats")), sanitized);
    emit coordinateFormatsChanged();
}

QString ApplicationProfiles::formatCoordinates(const QString &id, const QPointF &location) const
{
    return CoordinateFormats::format(id, location);
}

QString ApplicationProfiles::coordinateFormatTitle(const QString &id) const
{
    return CoordinateFormats::title(id);
}

QVariantList ApplicationProfiles::searchProjectedFormats(const QString &query, const QStringList &excluded) const
{
    return ProjectedCoordinates::search(query, excluded);
}

void ApplicationProfiles::setUnit(const QString &setting, int unit, int maximum)
{
    const auto key = unitKey(setting);
    if (unit < 0 || unit > maximum || m_settings.value(key, -1).toInt() == unit)
        return;
    m_settings.setValue(key, unit);
    emit unitsChanged();
}

UnitFormatter::DistanceUnit ApplicationProfiles::distanceUnit() const
{
    const QLocale locale;
    auto fallback = UnitFormatter::KilometersMeters;
    if (locale.territory() == QLocale::UnitedStates)
        fallback = UnitFormatter::MilesFeet;
    else if (locale.territory() == QLocale::UnitedKingdom)
        fallback = UnitFormatter::MilesMeters;
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("distance"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::NauticalFeet
        ? UnitFormatter::DistanceUnit(saved) : fallback;
}

UnitFormatter::SpeedUnit ApplicationProfiles::speedUnit() const
{
    const auto distance = distanceUnit();
    auto fallback = UnitFormatter::MilesPerHour;
    if (routingProfile() == QStringLiteral("pedestrian")) {
        if (distance == UnitFormatter::KilometersMeters)
            fallback = UnitFormatter::MinutesPerKilometer;
    } else if (routingProfile() == QStringLiteral("boat") || distance == UnitFormatter::NauticalMeters
               || distance == UnitFormatter::NauticalFeet) {
        fallback = UnitFormatter::Knots;
    } else if (distance == UnitFormatter::KilometersMeters) {
        fallback = UnitFormatter::KilometersPerHour;
    }
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("speed"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::Knots ? UnitFormatter::SpeedUnit(saved) : fallback;
}

UnitFormatter::AltitudeUnit ApplicationProfiles::altitudeUnit() const
{
    const auto distance = distanceUnit();
    const bool feet = distance == UnitFormatter::MilesFeet || distance == UnitFormatter::MilesYards
        || distance == UnitFormatter::NauticalFeet;
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("altitude"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::Feet ? UnitFormatter::AltitudeUnit(saved)
        : feet ? UnitFormatter::Feet : UnitFormatter::Meters;
}

void ApplicationProfiles::setDistanceUnit(UnitFormatter::DistanceUnit unit)
{
    setUnit(QStringLiteral("distance"), unit, UnitFormatter::NauticalFeet);
}

void ApplicationProfiles::setSpeedUnit(UnitFormatter::SpeedUnit unit)
{
    setUnit(QStringLiteral("speed"), unit, UnitFormatter::Knots);
}

void ApplicationProfiles::setAltitudeUnit(UnitFormatter::AltitudeUnit unit)
{
    setUnit(QStringLiteral("altitude"), unit, UnitFormatter::Feet);
}

UnitFormatter::AngleUnit ApplicationProfiles::angleUnit() const
{
    return static_cast<UnitFormatter::AngleUnit>(angleUnitForProfile(m_active));
}

int ApplicationProfiles::angleUnitForProfile(const QString &id) const
{
    if (!hasProfile(id))
        return -1;
    bool valid = false;
    const auto saved = m_settings.value(QStringLiteral("units/%1/angle").arg(id)).toInt(&valid);
    return valid && saved >= UnitFormatter::SignedDegrees && saved <= UnitFormatter::Mils
        ? saved : UnitFormatter::SignedDegrees;
}

void ApplicationProfiles::setAngleUnit(UnitFormatter::AngleUnit unit)
{
    setAngleUnitForProfile(m_active, unit);
}

bool ApplicationProfiles::setAngleUnitForProfile(const QString &id, int unit)
{
    if (!hasProfile(id) || unit < UnitFormatter::SignedDegrees || unit > UnitFormatter::Mils)
        return false;
    const auto key = QStringLiteral("units/%1/angle").arg(id);
    if (m_settings.value(key, -1).toInt() != unit) {
        m_settings.setValue(key, unit);
        emit profileAngleUnitChanged(id);
        if (id == m_active)
            emit unitsChanged();
    }
    return true;
}
