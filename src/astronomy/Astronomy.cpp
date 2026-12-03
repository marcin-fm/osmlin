#include "Astronomy.h"

#include "astronomy.h"

#include <QFileInfo>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <QVariantMap>
#include <cmath>

namespace {
constexpr qint64 j2000 = 946728000000;
constexpr qint64 dayMs = 86400000;

astro_time_t toAstroTime(const QDateTime &date)
{
    return Astronomy_TimeFromDays(double(date.toMSecsSinceEpoch() - j2000) / dayMs);
}

QDateTime fromAstroTime(const astro_time_t &date)
{
    return QDateTime::fromMSecsSinceEpoch(j2000 + std::llround(date.ut * dayMs), QTimeZone::UTC);
}

bool valid(const QPointF &location, const QDateTime &date)
{
    return QGeoCoordinate(location.y(), location.x()).isValid() && date.isValid()
        && date.date().year() >= 1900 && date.date().year() <= 2100;
}

struct Body
{
    astro_body_t id;
    const char *name;
};

constexpr Body bodies[] = {
    {BODY_SUN, QT_TRANSLATE_NOOP("Astronomy", "Sun")},
    {BODY_MOON, QT_TRANSLATE_NOOP("Astronomy", "Moon")},
    {BODY_MERCURY, QT_TRANSLATE_NOOP("Astronomy", "Mercury")},
    {BODY_VENUS, QT_TRANSLATE_NOOP("Astronomy", "Venus")},
    {BODY_MARS, QT_TRANSLATE_NOOP("Astronomy", "Mars")},
    {BODY_JUPITER, QT_TRANSLATE_NOOP("Astronomy", "Jupiter")},
    {BODY_SATURN, QT_TRANSLATE_NOOP("Astronomy", "Saturn")},
    {BODY_URANUS, QT_TRANSLATE_NOOP("Astronomy", "Uranus")},
    {BODY_NEPTUNE, QT_TRANSLATE_NOOP("Astronomy", "Neptune")},
};

QString eclipseKind(astro_eclipse_kind_t kind)
{
    switch (kind) {
    case ECLIPSE_TOTAL: return Astronomy::tr("Total");
    case ECLIPSE_ANNULAR: return Astronomy::tr("Annular");
    case ECLIPSE_PARTIAL: return Astronomy::tr("Partial");
    case ECLIPSE_PENUMBRAL: return Astronomy::tr("Penumbral");
    default: return {};
    }
}
}

Astronomy::Astronomy(QSettings &settings)
    : m_settings(&settings)
{
    const auto path = settings.value(QStringLiteral("astronomy/catalogPath")).toString();
    if (!path.isEmpty())
        loadCatalog(QUrl::fromLocalFile(path));
}

QDateTime Astronomy::adjustObservationTime(const QDateTime &date, const QString &field, int direction) const
{
    if (!date.isValid() || (direction != -1 && direction != 1))
        return date;
    QDateTime result;
    if (field == QLatin1String("year"))
        result = date.addYears(direction);
    else if (field == QLatin1String("month"))
        result = date.addMonths(direction);
    else if (field == QLatin1String("day"))
        result = date.addDays(direction);
    else if (field == QLatin1String("hour"))
        result = date.addSecs(direction * 3600);
    else if (field == QLatin1String("minute"))
        result = date.addSecs(direction * 300);
    else
        return date;
    return result.isValid() && result.date().year() >= 1900 && result.date().year() <= 2100
        ? result : date;
}

QString Astronomy::catalogName() const
{
    return m_catalogName;
}

bool Astronomy::hasConstellations() const
{
    return !m_constellationLines.isEmpty();
}

bool Astronomy::loadCatalog(const QUrl &file)
{
    if (!file.isLocalFile())
        return false;
    const QFileInfo info(file.toLocalFile());
    if (!info.isFile() || !info.isReadable())
        return false;

    QList<CatalogObject> catalog;
    QHash<int, QPointF> constellationStars;
    QList<QPair<int, int>> constellationLines;
    const QString connection = QUuid::createUuid().toString();
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(info.absoluteFilePath());
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (database.open()) {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral(
                "SELECT name, ra, dec FROM Objects "
                "WHERE type NOT IN ('constellations', 'solar_system') "
                "AND typeof(ra) IN ('integer', 'real') AND ra >= 0 AND ra < 24 "
                "AND typeof(dec) IN ('integer', 'real') AND dec BETWEEN -90 AND 90 "
                "AND typeof(mag) IN ('integer', 'real') AND mag <= 6.5 "
                "AND typeof(name) = 'text' AND length(name) BETWEEN 1 AND 160 "
                "ORDER BY mag, name LIMIT 500"))) {
                while (query.next()) {
                    const auto name = query.value(0).toString().trimmed();
                    if (!name.isEmpty())
                        catalog.append({name, query.value(1).toDouble(), query.value(2).toDouble()});
                }
            }

            QSet<int> identifiers;
            if (query.exec(QStringLiteral(
                "SELECT lines FROM Objects WHERE type = 'constellations' "
                "AND typeof(lines) = 'text' AND length(lines) <= 32768 LIMIT 128"))) {
                while (query.next()) {
                    const auto lines = QJsonDocument::fromJson(query.value(0).toByteArray()).array();
                    for (const auto &line : lines) {
                        if (constellationLines.size() >= 2048)
                            break;
                        const auto pair = line.toArray();
                        if (pair.size() < 2)
                            continue;
                        const int first = pair.at(0).toInt();
                        const int second = pair.at(1).toInt();
                        if (first <= 0 || second <= 0 || first == second)
                            continue;
                        constellationLines.append({first, second});
                        identifiers.insert(first);
                        identifiers.insert(second);
                    }
                }
            }
            if (!identifiers.isEmpty() && query.exec(QStringLiteral(
                "SELECT hip, ra, dec FROM Objects "
                "WHERE hip > 0 AND type = 'star' "
                "AND typeof(ra) IN ('integer', 'real') AND ra >= 0 AND ra < 24 "
                "AND typeof(dec) IN ('integer', 'real') AND dec BETWEEN -90 AND 90"))) {
                while (query.next()) {
                    const int id = query.value(0).toInt();
                    if (identifiers.remove(id))
                        constellationStars.insert(id, QPointF(query.value(1).toDouble(), query.value(2).toDouble()));
                    if (identifiers.isEmpty())
                        break;
                }
            }
            constellationLines.removeIf([&](const auto &line) {
                return !constellationStars.contains(line.first) || !constellationStars.contains(line.second);
            });
        }
    }
    QSqlDatabase::removeDatabase(connection);
    if (catalog.isEmpty())
        return false;
    m_catalog = std::move(catalog);
    m_constellationStars = std::move(constellationStars);
    m_constellationLines = std::move(constellationLines);
    m_catalogName = info.fileName();
    if (m_settings)
        m_settings->setValue(QStringLiteral("astronomy/catalogPath"), info.absoluteFilePath());
    emit catalogChanged();
    return true;
}

void Astronomy::removeCatalog(const QUrl &file)
{
    if (!m_settings || !file.isLocalFile()
        || m_settings->value(QStringLiteral("astronomy/catalogPath")).toString() != file.toLocalFile())
        return;
    m_settings->remove(QStringLiteral("astronomy/catalogPath"));
    m_catalog.clear();
    m_constellationStars.clear();
    m_constellationLines.clear();
    m_catalogName.clear();
    emit catalogChanged();
}

QVariantList Astronomy::sky(const QPointF &location, const QDateTime &date) const
{
    if (!valid(location, date))
        return {};
    const auto observer = Astronomy_MakeObserver(location.y(), location.x(), 0);
    auto time = toAstroTime(date);
    QVariantList result;
    for (const auto &body : bodies) {
        const auto equatorial = Astronomy_Equator(body.id, &time, observer, EQUATOR_OF_DATE, ABERRATION);
        if (equatorial.status != ASTRO_SUCCESS)
            continue;
        const auto horizon = Astronomy_Horizon(&time, observer, equatorial.ra, equatorial.dec,
                                               REFRACTION_NORMAL);
        result.append(QVariantMap{{QStringLiteral("name"), tr(body.name)},
                                  {QStringLiteral("azimuth"), horizon.azimuth},
                                  {QStringLiteral("altitude"), horizon.altitude}});
    }
    for (const auto &object : m_catalog) {
        const auto horizon = Astronomy_Horizon(&time, observer, object.rightAscension,
                                               object.declination, REFRACTION_NORMAL);
        result.append(QVariantMap{{QStringLiteral("name"), object.name},
                                  {QStringLiteral("azimuth"), horizon.azimuth},
                                  {QStringLiteral("altitude"), horizon.altitude},
                                  {QStringLiteral("catalogObject"), true}});
    }
    return result;
}

QVariantList Astronomy::constellationLines(const QPointF &location, const QDateTime &date) const
{
    if (!valid(location, date))
        return {};
    const auto observer = Astronomy_MakeObserver(location.y(), location.x(), 0);
    auto time = toAstroTime(date);
    QHash<int, QPointF> horizonStars;
    for (auto it = m_constellationStars.constBegin(); it != m_constellationStars.constEnd(); ++it) {
        const auto horizon = Astronomy_Horizon(&time, observer, it->x(), it->y(), REFRACTION_NORMAL);
        if (horizon.altitude >= 0)
            horizonStars.insert(it.key(), QPointF(horizon.azimuth, horizon.altitude));
    }

    QVariantList result;
    for (const auto &line : m_constellationLines) {
        if (horizonStars.contains(line.first) && horizonStars.contains(line.second))
            result.append(QVariantMap{{QStringLiteral("start"), horizonStars.value(line.first)},
                                      {QStringLiteral("end"), horizonStars.value(line.second)}});
    }
    return result;
}

QVariantList Astronomy::eclipses(const QPointF &location, const QDateTime &date) const
{
    if (!valid(location, date))
        return {};
    const auto observer = Astronomy_MakeObserver(location.y(), location.x(), 0);
    const auto time = toAstroTime(date);
    QVariantList result;
    const auto solar = Astronomy_SearchLocalSolarEclipse(time, observer);
    if (solar.status == ASTRO_SUCCESS) {
        result.append(QVariantMap{
            {QStringLiteral("name"), tr("Solar eclipse at map center")},
            {QStringLiteral("kind"), eclipseKind(solar.kind)},
            {QStringLiteral("start"), fromAstroTime(solar.partial_begin.time)},
            {QStringLiteral("peak"), fromAstroTime(solar.peak.time)},
            {QStringLiteral("end"), fromAstroTime(solar.partial_end.time)},
            {QStringLiteral("altitude"), solar.peak.altitude},
        });
    }
    const auto lunar = Astronomy_SearchLunarEclipse(time);
    if (lunar.status == ASTRO_SUCCESS) {
        auto peak = lunar.peak;
        const auto equatorial = Astronomy_Equator(BODY_MOON, &peak, observer, EQUATOR_OF_DATE, ABERRATION);
        const auto horizon = Astronomy_Horizon(&peak, observer, equatorial.ra, equatorial.dec,
                                               REFRACTION_NORMAL);
        const auto duration = lunar.sd_penum / (24 * 60);
        result.append(QVariantMap{
            {QStringLiteral("name"), tr("Lunar eclipse")},
            {QStringLiteral("kind"), eclipseKind(lunar.kind)},
            {QStringLiteral("start"), fromAstroTime(Astronomy_AddDays(peak, -duration))},
            {QStringLiteral("peak"), fromAstroTime(peak)},
            {QStringLiteral("end"), fromAstroTime(Astronomy_AddDays(peak, duration))},
            {QStringLiteral("altitude"), horizon.altitude},
        });
    }
    return result;
}
