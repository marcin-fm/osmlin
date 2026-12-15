#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/MapRendererTypes.h>

#include "ProjectedCoordinates.h"

#include <proj.h>

#include <QCollator>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QMutex>
#include <QRegularExpression>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace {

struct ReferenceSystem {
    int code;
    QString title;
    QString area;
};

using Context = std::unique_ptr<PJ_CONTEXT, decltype(&proj_context_destroy)>;
using Projection = std::unique_ptr<PJ, decltype(&proj_destroy)>;
using GridProjection = OsmAnd::GridConfiguration::Projection;

QString resourcesPath()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj");
}

Context createContext()
{
    Context context(proj_context_create(), proj_context_destroy);
    if (context) {
        const auto directory = QFile::encodeName(resourcesPath());
        const char *path = directory.constData();
        proj_context_set_search_paths(context.get(), 1, &path);
        proj_context_set_enable_network(context.get(), false);
        proj_log_level(context.get(), PJ_LOG_NONE);
    }
    return context;
}

QList<ReferenceSystem> loadCatalog()
{
    auto context = createContext();
    const std::unique_ptr<PROJ_CRS_LIST_PARAMETERS, decltype(&proj_get_crs_list_parameters_destroy)>
        parameters(proj_get_crs_list_parameters_create(), proj_get_crs_list_parameters_destroy);
    if (!context || !parameters)
        return {};
    const PJ_TYPE type = PJ_TYPE_PROJECTED_CRS;
    parameters->types = &type;
    parameters->typesCount = 1;
    int count = 0;
    const std::unique_ptr<PROJ_CRS_INFO *, decltype(&proj_crs_info_list_destroy)> entries(
        proj_get_crs_info_list_from_database(context.get(), "EPSG", parameters.get(), &count),
        proj_crs_info_list_destroy);
    QList<ReferenceSystem> result;
    if (!entries)
        return result;
    result.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto *entry = entries.get()[i];
        result.append({QString::fromLatin1(entry->code).toInt(), QString::fromUtf8(entry->name),
                       QString::fromUtf8(entry->area_name)});
    }
    const QCollator collator;
    std::sort(result.begin(), result.end(), [&collator](const ReferenceSystem &left, const ReferenceSystem &right) {
        const int order = collator.compare(left.title, right.title);
        return order == 0 ? left.code < right.code : order < 0;
    });
    return result;
}

const QList<ReferenceSystem> &catalog()
{
    static const auto systems = loadCatalog();
    return systems;
}

std::optional<QPointF> transform(int code, const QPointF &point, PJ_DIRECTION direction)
{
    auto context = createContext();
    if (!context || !std::isfinite(point.x()) || !std::isfinite(point.y()))
        return {};
    if (direction == PJ_FWD && (std::abs(point.x()) > 180 || std::abs(point.y()) > 90))
        return {};
    const auto number = QByteArray::number(code);
    const Projection target(proj_create_from_database(context.get(), "EPSG", number.constData(),
                                                       PJ_CATEGORY_CRS, false, nullptr), proj_destroy);
    if (!target || proj_get_type(target.get()) != PJ_TYPE_PROJECTED_CRS)
        return {};
    const auto name = "EPSG:" + number;
    const Projection transform(proj_create_crs_to_crs(context.get(), "EPSG:4326", name.constData(), nullptr),
                               proj_destroy);
    if (!transform)
        return {};
    const Projection normalized(proj_normalize_for_visualization(context.get(), transform.get()), proj_destroy);
    if (!normalized)
        return {};
    const auto result = proj_trans(normalized.get(), direction, proj_coord(point.x(), point.y(), 0, 0));
    if (!std::isfinite(result.xy.x) || !std::isfinite(result.xy.y) || proj_errno(normalized.get()))
        return {};
    if (direction == PJ_INV) {
        if (std::abs(result.xy.x) > 180 || std::abs(result.xy.y) > 90)
            return {};
        // Some inverse projections saturate at the pole without reporting an error.
        const auto roundTrip = proj_trans(normalized.get(), PJ_FWD, result);
        const double tolerance = std::max(0.1, 1e-8 * std::hypot(point.x(), point.y()));
        if (proj_errno(normalized.get()) || !std::isfinite(roundTrip.xy.x)
            || !std::isfinite(roundTrip.xy.y)
            || std::hypot(roundTrip.xy.x - point.x(), roundTrip.xy.y - point.y()) > tolerance)
            return {};
    }
    return QPointF(result.xy.x, result.xy.y);
}

QByteArray methodCode(PJ_CONTEXT *context, const PJ *operation)
{
    const char *authority = nullptr;
    const char *code = nullptr;
    if (operation && proj_coordoperation_get_method_info(context, operation, nullptr, &authority, &code)
        && QByteArrayView(authority) == "EPSG")
        return QByteArray(code);
    return {};
}

std::optional<std::array<double, 7>> datumShift(PJ_CONTEXT *context, const PJ *crs,
                                               double west, double south, double east, double north)
{
    const Projection base(proj_crs_get_geodetic_crs(context, crs), proj_destroy);
    if (!base)
        return {};
    if (QByteArrayView(proj_get_id_auth_name(base.get(), 0)) == "EPSG"
        && QByteArrayView(proj_get_id_code(base.get(), 0)) == "4326")
        return std::array<double, 7>{};

    const Projection wgs84(proj_create_from_database(context, "EPSG", "4326", PJ_CATEGORY_CRS, false, nullptr),
                           proj_destroy);
    const std::unique_ptr<PJ_OPERATION_FACTORY_CONTEXT, decltype(&proj_operation_factory_context_destroy)>
        factory(proj_create_operation_factory_context(context, "EPSG"), proj_operation_factory_context_destroy);
    if (!wgs84 || !factory)
        return {};
    proj_operation_factory_context_set_area_of_interest(context, factory.get(), west, south, east, north);
    proj_operation_factory_context_set_spatial_criterion(context, factory.get(),
                                                         PROJ_SPATIAL_CRITERION_STRICT_CONTAINMENT);
    proj_operation_factory_context_set_allow_use_intermediate_crs(context, factory.get(),
                                                                  PROJ_INTERMEDIATE_CRS_USE_NEVER);
    proj_operation_factory_context_set_allow_ballpark_transformations(context, factory.get(), false);
    const std::unique_ptr<PJ_OBJ_LIST, decltype(&proj_list_destroy)>
        transformations(proj_create_operations(context, base.get(), wgs84.get(), factory.get()), proj_list_destroy);
    if (!transformations)
        return {};
    const int count = proj_list_get_count(transformations.get());
    for (int i = 0; i < count; ++i) {
        const Projection operation(proj_list_get(context, transformations.get(), i), proj_destroy);
        const auto method = methodCode(context, operation.get());
        if (method != "9603" && method != "9606" && method != "9607")
            continue;
        std::array<double, 7> shift{};
        // PROJ returns all three methods in position-vector convention.
        if (proj_coordoperation_get_towgs84_values(context, operation.get(), shift.data(), shift.size(), false)
            && std::all_of(shift.begin(), shift.end(), [](double value) { return std::isfinite(value); }))
            return shift;
    }
    return {};
}

}

int ProjectedCoordinates::code(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("^epsg:\\s*([0-9]+)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    return pattern.match(id.trimmed()).captured(1).toInt();
}

QString ProjectedCoordinates::id(int code)
{
    return QStringLiteral("epsg:%1").arg(code);
}

QString ProjectedCoordinates::title(int code)
{
    const auto &systems = catalog();
    const auto match = std::find_if(systems.cbegin(), systems.cend(),
                                    [code](const ReferenceSystem &system) { return system.code == code; });
    return match == systems.cend() ? QStringLiteral("EPSG:%1").arg(code) : match->title;
}

QVariantList ProjectedCoordinates::search(const QString &query, const QStringList &excluded, bool forGrid)
{
    auto filter = query.simplified();
    if (filter.startsWith(QLatin1String("epsg:"), Qt::CaseInsensitive))
        filter = filter.mid(5).trimmed();
    const bool numeric = !filter.isEmpty() && std::all_of(filter.cbegin(), filter.cend(),
                                                        [](QChar digit) { return digit.isDigit(); });
    const qsizetype limit = filter.isEmpty() && !forGrid ? 1000 : 50;
    QVariantList result;
    for (const auto &system : catalog()) {
        const auto number = QString::number(system.code);
        if (!(numeric ? number.startsWith(filter) : filter.isEmpty()
              || system.title.contains(filter, Qt::CaseInsensitive)
              || system.area.contains(filter, Qt::CaseInsensitive)))
            continue;
        const bool exact = numeric && number == filter;
        if (result.size() >= limit && !exact)
            continue;
        const auto systemId = id(system.code);
        if (excluded.contains(systemId))
            continue;
        OsmAnd::GridConfiguration grid;
        if (forGrid && !configureGrid(system.code, grid))
            continue;
        const QVariantMap entry{{QStringLiteral("id"), systemId}, {QStringLiteral("title"), system.title},
                                {QStringLiteral("code"), system.code}, {QStringLiteral("area"), system.area}};
        if (exact)
            result.prepend(entry);
        else
            result.append(entry);
        if (!numeric && result.size() == limit)
            break;
    }
    if (result.size() > limit)
        result.removeLast();
    return result;
}

namespace {

bool loadGrid(int code, OsmAnd::GridConfiguration &grid)
{
    auto context = createContext();
    if (!context)
        return false;
    const auto number = QByteArray::number(code);
    const Projection crs(proj_create_from_database(context.get(), "EPSG", number.constData(),
                                                   PJ_CATEGORY_CRS, false, nullptr), proj_destroy);
    if (!crs || proj_get_type(crs.get()) != PJ_TYPE_PROJECTED_CRS || proj_is_deprecated(crs.get()))
        return false;
    const Projection conversion(proj_crs_get_coordoperation(context.get(), crs.get()), proj_destroy);
    const auto method = methodCode(context.get(), conversion.get());
    GridProjection projection;
    if (method == "9807")
        projection = GridProjection::TM;
    else if (method == "9809")
        projection = GridProjection::OSTEREO;
    else if (method == "9815")
        projection = GridProjection::HOMV2;
    else
        return false;

    const Projection axes(proj_crs_get_coordinate_system(context.get(), crs.get()), proj_destroy);
    if (!axes || proj_cs_get_axis_count(context.get(), axes.get()) != 2)
        return false;
    for (int i = 0; i < 2; ++i) {
        const char *unit = nullptr;
        if (!proj_cs_get_axis_info(context.get(), axes.get(), i, nullptr, nullptr, nullptr,
                                   nullptr, nullptr, nullptr, &unit) || QByteArrayView(unit) != "9001")
            return false;
    }
    const int parameterCount = proj_coordoperation_get_param_count(context.get(), conversion.get());
    for (int i = 0; i < parameterCount; ++i) {
        const char *code = nullptr;
        if (!proj_coordoperation_get_param(context.get(), conversion.get(), i, nullptr, nullptr, nullptr, nullptr,
                                           nullptr, nullptr, nullptr, nullptr, &code, nullptr))
            return false;
        const QByteArrayView unit(code);
        if (unit != "9001" && unit != "9102" && unit != "9110" && unit != "9122" && unit != "9201")
            return false;
    }
    double west, south, east, north;
    if (!proj_get_area_of_use(context.get(), crs.get(), &west, &south, &east, &north, nullptr)
        || !(west < east && south < north))
        return false;
    const auto shift = datumShift(context.get(), crs.get(), west, south, east, north);
    if (!shift)
        return false;

    OsmAnd::CoordinateTransformer transformer(resourcesPath(), code);
    OsmAnd::PointD lonBounds, latBounds, ellipsoid, origin, offset, scale;
    if (!transformer.getConstants(projection, lonBounds, latBounds, ellipsoid, origin, offset, scale)
        || !(ellipsoid.x > 0 && scale.x > 0) || !std::isfinite(scale.y))
        return false;

    grid.secondaryProjection = projection;
    grid.setProjectionParameters();
    grid.setSecondaryProjectionConstants(projection, lonBounds, latBounds, ellipsoid, origin, offset, scale);
    const auto &[x, y, z, rx, ry, rz, ppm] = *shift;
    const double arcsecond = qDegreesToRadians(1.0 / 3600);
    grid.setSecondaryEllipsoidParameters({-x / 1000, -y / 1000}, {-z / 1000, 0},
                                        {-rx * arcsecond, -ry * arcsecond}, {-rz * arcsecond, 1 - ppm * 1e-6});
    return true;
}

}

bool ProjectedCoordinates::configureGrid(int code, OsmAnd::GridConfiguration &grid)
{
    if (code <= 0)
        return false;
    static QMutex mutex;
    static QHash<int, std::optional<OsmAnd::GridConfiguration>> configurations;
    const QMutexLocker lock(&mutex);
    auto it = configurations.constFind(code);
    if (it == configurations.cend()) {
        OsmAnd::GridConfiguration configuration;
        const bool available = loadGrid(code, configuration);
        it = configurations.insert(code, available ? std::optional(configuration) : std::nullopt);
    }
    if (!it.value())
        return false;
    grid.secondaryProjection = it.value()->secondaryProjection;
    grid.setProjectionParameters();
    grid.gridParameters[1] = it.value()->gridParameters[1];
    return true;
}

QString ProjectedCoordinates::format(int code, const QPointF &location)
{
    const auto projected = transform(code, location, PJ_FWD);
    if (!projected)
        return {};
    const QLocale locale(QLocale::English, QLocale::UnitedStates);
    return QStringLiteral("%1, %2").arg(locale.toString(projected->x(), 'f', 2).replace(u',', u' '),
                                      locale.toString(projected->y(), 'f', 2).replace(u',', u' '));
}

std::optional<QPointF> ProjectedCoordinates::parse(const QString &query)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^(epsg:\\s*[0-9]+)\\s+([-+]?[0-9]+(?: [0-9]{3})*(?:[.,][0-9]+)?)[,;]\\s*"
        "([-+]?[0-9]+(?: [0-9]{3})*(?:[.,][0-9]+)?)$"), QRegularExpression::CaseInsensitiveOption);
    const auto parts = pattern.match(query.simplified());
    if (!parts.hasMatch())
        return {};
    const auto number = [&parts](int index, bool *ok) {
        return parts.captured(index).remove(u' ').replace(u',', u'.').toDouble(ok);
    };
    bool eastingValid, northingValid;
    const double easting = number(2, &eastingValid);
    const double northing = number(3, &northingValid);
    if (!eastingValid || !northingValid)
        return {};
    return transform(code(parts.captured(1)), QPointF(easting, northing), PJ_INV);
}
