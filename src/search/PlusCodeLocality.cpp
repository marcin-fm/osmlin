#include <OsmAndCore/QtExtensions.h>

#include "PlusCodeLocality.h"

#include "CoordinateFormats.h"

#include <OsmAndCore.h>
#include <OsmAndCore/CollatorStringMatcher.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/Search/AmenitiesByNameSearch.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QRegularExpression>

#include <algorithm>

namespace PlusCodeLocalitySearch {
namespace {
const QRegularExpression addressSeparators(QStringLiteral(R"([\s,;]+)"));

class LocalityQueryController final : public OsmAnd::IQueryController {
public:
    explicit LocalityQueryController(std::shared_ptr<const OsmAnd::IQueryController> parent)
        : m_parent(std::move(parent)) {}

    bool isAborted() const override
    {
        return m_accepted >= 501 || m_parent->isAborted();
    }

    void accept() { ++m_accepted; }

private:
    std::shared_ptr<const OsmAnd::IQueryController> m_parent;
    int m_accepted = 0;
};
}

std::optional<PlusCodeLocality> parse(const QString &query, const QPointF &center)
{
    const auto text = query.simplified();
    const auto separator = text.indexOf(u' ');
    if (separator < 0)
        return {};
    const auto code = text.first(separator);
    const auto fallback = CoordinateFormats::recoverShortPlusCode(code, center);
    if (!fallback)
        return {};
    const auto words = text.sliced(separator + 1).split(addressSeparators, Qt::SkipEmptyParts);
    return PlusCodeLocality{code, words.value(0), *fallback};
}

QList<MapSearch::Result> findLocation(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const PlusCodeLocality &locality, const QPointF &center, const QString &language,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    static const QStringList settlementTypes{QStringLiteral("village"), QStringLiteral("town"),
                                             QStringLiteral("city")};
    OsmAnd::AmenitiesByNameSearch::Criteria criteria;
    criteria.name = locality.name;
    criteria.xy31 = OsmAnd::Utilities::convertLatLonTo31({center.y(), center.x()});
    const OsmAnd::CollatorStringMatcher prefix(locality.name, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    const OsmAnd::CollatorStringMatcher exact(locality.name, OsmAnd::StringMatcherMode::CHECK_EQUALS);
    auto limit = std::make_shared<LocalityQueryController>(controller);
    std::optional<QPointF> bestLocation;
    std::pair<qsizetype, qint64> bestRank{-1, -1};
    OsmAnd::AmenitiesByNameSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
        if (limit->isAborted())
            return;
        const auto &poi = *static_cast<const OsmAnd::AmenitiesByNameSearch::ResultEntry &>(entry).amenity;
        const auto type = settlementTypes.indexOf(poi.subType);
        if (type < 0)
            return;
        const auto localizedName = poi.getName(language, false);
        const auto otherNames = poi.getOtherNames(false, {});
        const auto matches = [&](const auto &matcher) {
            return std::any_of(otherNames.cbegin(), otherNames.cend(),
                               [&](const auto &name) { return matcher.matches(name); });
        };
        if (!prefix.matches(localizedName) && !matches(prefix))
            return;

        limit->accept();
        bool populationValid = false;
        const auto population = poi.getDecodedValue(QStringLiteral("population")).toLongLong(&populationValid);
        // Android prefers an exact name before comparing settlement type and population.
        const bool exactName = exact.matches(poi.nativeName) || matches(exact);
        const std::pair<qsizetype, qint64> rank{type + (exactName ? 8 : 0), populationValid ? population : -1};
        if (rank > bestRank) {
            bestRank = rank;
            const auto point = OsmAnd::Utilities::convert31ToLatLon(poi.position31);
            bestLocation = QPointF(point.longitude, point.latitude);
        }
    }, limit);
    if (controller->isAborted())
        return {};
    const auto location = bestLocation
        ? CoordinateFormats::recoverShortPlusCode(locality.code, *bestLocation) : std::nullopt;
    const auto point = location.value_or(locality.fallback);
    MapSearch::Result result{QStringLiteral("%1, %2").arg(point.y(), 0, 'f', 6)
                                 .arg(point.x(), 0, 'f', 6),
                             MapSearch::tr("Coordinates"), point, 0, true};
    result.source = MapSearch::Result::Source::Coordinate;
    return {result};
}
}
