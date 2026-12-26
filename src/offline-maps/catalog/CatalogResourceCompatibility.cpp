#include "CatalogResourceCompatibility.h"

#include <QHash>
#include <QRegularExpression>

namespace CatalogResourceCompatibility {
namespace {

const QHash<QString, MapCatalog::Type> &catalogTypes()
{
    static const QHash<QString, MapCatalog::Type> types{
        {QStringLiteral("map"), MapCatalog::Type::Standard},
        {QStringLiteral("road_map"), MapCatalog::Type::Roads},
        {QStringLiteral("srtm_map"), MapCatalog::Type::Contours},
        {QStringLiteral("wikimap"), MapCatalog::Type::Wikipedia},
        {QStringLiteral("depthmap"), MapCatalog::Type::Depth},
        {QStringLiteral("depth"), MapCatalog::Type::DepthContour},
        {QStringLiteral("travel"), MapCatalog::Type::Travel},
        {QStringLiteral("starmap"), MapCatalog::Type::StarMap},
        {QStringLiteral("fonts"), MapCatalog::Type::Font},
        {QStringLiteral("hillshade"), MapCatalog::Type::Hillshade},
        {QStringLiteral("slope"), MapCatalog::Type::Slope},
        {QStringLiteral("sqlite"), MapCatalog::Type::Sqlite},
        {QStringLiteral("geotiff"), MapCatalog::Type::GeoTiff},
        {QStringLiteral("gpx"), MapCatalog::Type::Gpx},
        {QStringLiteral("weather"), MapCatalog::Type::Weather},
        {QStringLiteral("voice"), MapCatalog::Type::Voice},
    };
    return types;
}

bool matches(const QRegularExpression &pattern, const QString &name)
{
    return pattern.match(name).hasMatch();
}

}

std::optional<Resource> classify(const QString &tag, const QString &archiveName)
{
    static const QRegularExpression obfName(
        QStringLiteral(R"(^([A-Za-z0-9][A-Za-z0-9_.-]*)_2(\.(?:road|srtm|srtmf|wiki|depth|travel))?\.obf\.zip$)"));
    static const QRegularExpression voiceName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_-]*_0\.voice\.zip\z)"));
    static const QRegularExpression weatherName(
        QStringLiteral(R"(\AWeather_[A-Za-z0-9][A-Za-z0-9_.-]*\.tifsqlite\.zip\z)"));
    static const QRegularExpression gpxName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.gpx\z)"));
    static const QRegularExpression geoTiffName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.tif\z)"));
    static const QRegularExpression sqliteName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.sqlitedb\z)"));
    static const QRegularExpression fontName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.otf\.zip\z)"));
    static const QRegularExpression starName(
        QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\.stardb\.gz\z)"));

    const auto type = catalogTypes().constFind(tag);
    const bool deprecated = tag == QLatin1String("deleted_map");
    if (type == catalogTypes().cend() && !deprecated)
        return std::nullopt;

    const auto resourceType = type == catalogTypes().cend()
        ? MapCatalog::Type::Standard : *type;
    if (resourceType == MapCatalog::Type::Voice) {
        return matches(voiceName, archiveName)
            ? std::optional<Resource>{{archiveName, archiveName, MapCatalog::Type::Voice, false}}
            : std::nullopt;
    }
    if (resourceType == MapCatalog::Type::Weather) {
        if (!matches(weatherName, archiveName))
            return std::nullopt;
        const auto localName = archiveName.mid(8).chopped(4);
        return Resource{archiveName, localName, MapCatalog::Type::Weather, false};
    }
    if (resourceType == MapCatalog::Type::Gpx) {
        return matches(gpxName, archiveName)
            ? std::optional<Resource>{{archiveName, archiveName, MapCatalog::Type::Gpx, false}}
            : std::nullopt;
    }
    if (resourceType == MapCatalog::Type::GeoTiff) {
        if (!matches(geoTiffName, archiveName))
            return std::nullopt;
        auto localName = archiveName;
        localName.replace(u'_', u' ');
        return Resource{archiveName, localName, MapCatalog::Type::GeoTiff, false};
    }
    if (!deprecated && (resourceType == MapCatalog::Type::Hillshade || resourceType == MapCatalog::Type::Slope
        || resourceType == MapCatalog::Type::Sqlite || resourceType == MapCatalog::Type::Standard)) {
        if (matches(sqliteName, archiveName)) {
            auto localName = archiveName;
            auto normalizedType = resourceType == MapCatalog::Type::Standard
                ? MapCatalog::Type::Sqlite : resourceType;
            if (normalizedType == MapCatalog::Type::Hillshade || normalizedType == MapCatalog::Type::Slope) {
                const auto prefix = normalizedType == MapCatalog::Type::Hillshade
                    ? QStringLiteral("Hillshade") : QStringLiteral("Slope");
                auto base = archiveName.chopped(9);
                if (base.startsWith(prefix + u'_', Qt::CaseSensitive))
                    base.remove(0, prefix.size() + 1);
                localName = prefix + u' ' + base.replace(u'_', u' ') + QStringLiteral(".sqlitedb");
            }
            return Resource{archiveName, localName, normalizedType, false};
        }
    }
    if (resourceType == MapCatalog::Type::Font) {
        if (!matches(fontName, archiveName))
            return std::nullopt;
        return Resource{archiveName, archiveName.chopped(4), MapCatalog::Type::Font, false};
    }
    if (resourceType == MapCatalog::Type::StarMap) {
        if (!matches(starName, archiveName))
            return std::nullopt;
        return Resource{archiveName, archiveName.chopped(3), MapCatalog::Type::StarMap, false};
    }

    const auto match = obfName.match(archiveName);
    if (!match.hasMatch())
        return std::nullopt;
    const auto localName = match.captured(1) + match.captured(2) + QStringLiteral(".obf");
    const auto fileType = MapCatalog::fileType(localName);
    const bool accepted = deprecated
        ? (fileType == MapCatalog::Type::Standard || fileType == MapCatalog::Type::Roads)
        : fileType == resourceType
            || (resourceType == MapCatalog::Type::DepthContour && fileType == MapCatalog::Type::Standard);
    if (!accepted)
        return std::nullopt;
    return Resource{archiveName, localName,
                    tag == QLatin1String("depth") ? MapCatalog::Type::DepthContour : fileType,
                    deprecated};
}

}
