#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/CollatorStringMatcher.h>
#include <OsmAndCore/ICoreResourcesProvider.h>

#include "PoiInterpretation.h"
#include "search/PoiConditions.h"

#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>

namespace {
struct Catalog {
    QMap<QString, QVariantMap> types;
    QHash<QString, QString> additionalTags;
};

const Catalog &catalog()
{
    static const auto data = [] {
        Catalog result;
        const auto provider = OsmAnd::getCoreResourcesProvider();
        if (!provider)
            return result;
        QXmlStreamReader xml(provider->getResource(QStringLiteral("poi/poi_types.xml")));
        while (xml.readNext() != QXmlStreamReader::Invalid && !xml.atEnd()) {
            if (!xml.isStartElement() || xml.attributes().value(u"no_edit") == u"true")
                continue;
            const auto attributes = xml.attributes();
            const auto name = attributes.value(u"name").toString();
            const auto tag = attributes.value(u"edit_tag").isEmpty() ? attributes.value(u"tag") : attributes.value(u"edit_tag");
            const auto value = attributes.value(u"edit_value").isEmpty() ? attributes.value(u"value") : attributes.value(u"edit_value");
            if (name.isEmpty() || tag.isEmpty())
                continue;
            if (xml.name() == u"poi_type" && !value.isEmpty() && attributes.value(u"hidden") != u"true"
                && !attributes.hasAttribute(u"deprecated_of")) {
                QVariantMap tags{{tag.toString(), value.toString()}};
                for (const auto keys : {std::pair{u"tag2", u"value2"}, std::pair{u"edit_tag2", u"edit_value2"}}) {
                    if (!attributes.value(keys.first).isEmpty() && !attributes.value(keys.second).isEmpty())
                        tags.insert(attributes.value(keys.first).toString(), attributes.value(keys.second).toString());
                }
                result.types.insert(name, tags);
            } else if (xml.name() == u"poi_additional") {
                result.additionalTags.insert(name, tag.toString());
            }
        }
        return xml.hasError() ? Catalog{} : result;
    }();
    return data;
}

}

QVariantList PoiInterpretation::types()
{
    QVariantList types;
    for (auto it = catalog().types.cbegin(); it != catalog().types.cend(); ++it) {
        auto title = it.key();
        title.replace(u'_', u' ');
        title.front() = title.front().toUpper();
        types.append(QVariantMap{{"id", it.key()}, {"title", title}});
    }
    return types;
}

QVariantMap PoiInterpretation::typeTags(const QString &type)
{
    return catalog().types.value(type);
}

QString PoiInterpretation::originId(const OsmAnd::Amenity &poi)
{
    constexpr quint64 propagatedNode = 1ULL << 49;
    const auto &id = poi.id;
    if (!id.isOsmId() || (id.id & propagatedNode) || id.isIdFromRelation()
        || id.isIdFromSplit() || id.makeAmenityRightShift() > (1LL << 41))
        return {};
    const auto osmId = id.makeAmenityRightShift();
    return osmId > 0 ? (id.id & 1 ? QStringLiteral("way/") : QStringLiteral("node/"))
        + QString::number(osmId) : QString();
}

QVariantMap PoiInterpretation::describe(const OsmAnd::Amenity &poi)
{
    // ObfConstants.getOsmEntityType and getOsmIdFromMapObjectId for amenities.
    constexpr quint64 propagatedNode = 1ULL << 49;
    const auto &id = poi.id;
    if (!id.isOsmId() || (id.id & (propagatedNode | 1)) || id.isIdFromRelation()
        || id.makeAmenityRightShift() > (1LL << 41))
        return {};
    const auto osmId = id.isShiftedID() ? id.getOsmId() : id.makeAmenityRightShift();
    if (osmId <= 0)
        return {};
    const auto categories = poi.getDecodedCategories();
    if (categories.isEmpty())
        return {};
    const auto key = categories.first().subcategory;
    auto tags = catalog().types.value(key);
    if (tags.isEmpty())
        return {};
    if (!poi.nativeName.isEmpty() && poi.nativeName != poi.getDecodedValue(QStringLiteral("ref"))
        && !key.endsWith(QLatin1String("_ref")))
        tags.insert(QStringLiteral("name"), poi.nativeName);
    const auto values = poi.getDecodedValuesHash();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const auto tag = catalog().additionalTags.value(it.key());
        if (!tag.isEmpty() && !tags.contains(tag) && !it.value().isEmpty() && it.value().size() <= 255)
            tags.insert(tag, it.value());
    }
    return {{"id", QString::number(osmId)}, {"tags", tags}, {"type", key}};
}

QVariantMap PoiInterpretation::details(const OsmAnd::Amenity &poi)
{
    auto result = describe(poi);
    const auto origin = originId(poi);
    if (!origin.isEmpty())
        result.insert(QStringLiteral("markerOrigin"), origin);
    QVariantMap names;
    if (!poi.nativeName.isEmpty())
        names.insert(QString(), poi.nativeName);
    for (auto it = poi.localizedNames.cbegin(); it != poi.localizedNames.cend(); ++it) {
        auto language = it.key();
        if (language.startsWith(QLatin1String("name:")))
            language.remove(0, 5);
        if (!language.isEmpty() && !it.value().trimmed().isEmpty())
            names.insert(language, it.value());
    }
    QVariantMap alternate;
    const auto values = poi.getDecodedValuesHash();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.key() == QLatin1String("alt_name") || it.key().startsWith(QLatin1String("alt_name:"))) {
            const auto language = it.key().mid(9);
            if (!it.value().trimmed().isEmpty())
                alternate.insert(language, it.value());
        }
    }
    if (!names.isEmpty())
        result.insert(QStringLiteral("names"), names);
    if (!alternate.isEmpty())
        result.insert(QStringLiteral("alternateNames"), alternate);
    const auto language = QLocale::languageToCode(QLocale().language());
    auto description = values.value(QStringLiteral("description:") + language).trimmed();
    if (description.isEmpty())
        description = values.value(QStringLiteral("description")).trimmed();
    if (description.isEmpty())
        description = values.value(QStringLiteral("description:en")).trimmed();
    if (!description.isEmpty())
        result.insert(QStringLiteral("description"), description);
    const auto wikipedia = values.value(QStringLiteral("wikipedia"));
    if (!wikipedia.isEmpty())
        result.insert(QStringLiteral("wikipedia"), wikipedia);
    const auto hours = poi.getDecodedValue(QStringLiteral("opening_hours")).trimmed();
    if (!hours.isEmpty()) {
        result.insert(QStringLiteral("openingHours"), hours);
        const auto open = PoiConditions::openingStatus(hours, QDateTime::currentDateTime());
        if (open.has_value())
            result.insert(QStringLiteral("openNow"), *open);
    }
    // MenuBuilder.handlePhoneClick uses [,;], while email and URLs use Amenity.SEPARATOR.
    QVariantList contacts;
    const QList<QPair<QString, QString>> contactKeys = {
        {QStringLiteral("phone"), QStringLiteral("phone")},
        {QStringLiteral("contact:phone"), QStringLiteral("phone")},
        {QStringLiteral("mobile"), QStringLiteral("mobile")},
        {QStringLiteral("contact:mobile"), QStringLiteral("mobile")},
        {QStringLiteral("email"), QStringLiteral("email")},
        {QStringLiteral("contact:email"), QStringLiteral("email")},
        {QStringLiteral("website"), QStringLiteral("website")},
        {QStringLiteral("contact:website"), QStringLiteral("website")},
        {QStringLiteral("url"), QStringLiteral("website")}
    };
    for (const auto &entry : contactKeys) {
        const auto text = values.value(entry.first).trimmed();
        if (text.isEmpty())
            continue;
        const bool phone = entry.second == QLatin1String("phone") || entry.second == QLatin1String("mobile");
        const auto parts = text.split(QRegularExpression(phone ? QStringLiteral("[,;]") : QStringLiteral(";")),
                                      Qt::SkipEmptyParts);
        QVariantList choices;
        for (const auto &part : parts) {
            const auto value = part.trimmed();
            if (value.isEmpty())
                continue;
            choices.append(QVariantMap{{QStringLiteral("text"), value},
                                       {QStringLiteral("url"), contactUrl(entry.second, value).toString()}});
        }
        if (!choices.isEmpty())
            contacts.append(QVariantMap{{QStringLiteral("kind"), entry.second},
                                        {QStringLiteral("text"), text},
                                        {QStringLiteral("choices"), choices}});
    }
    if (!contacts.isEmpty())
        result.insert(QStringLiteral("contacts"), contacts);
    return result;
}

QUrl PoiInterpretation::contactUrl(const QString &kind, const QString &value)
{
    const auto text = value.trimmed();
    if (kind == QLatin1String("phone") || kind == QLatin1String("mobile")) {
        static const QRegularExpression phone(QStringLiteral("^[+0-9][0-9 ()+.\\-]*$"));
        if (!phone.match(text).hasMatch())
            return {};
        auto number = text;
        number.remove(QRegularExpression(QStringLiteral("[ ().-]")));
        return QUrl(QStringLiteral("tel:") + number, QUrl::StrictMode);
    }
    if (kind == QLatin1String("email")) {
        static const QRegularExpression email(QStringLiteral("^[A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]+@[A-Za-z0-9-]+(?:\\.[A-Za-z0-9-]+)+$"));
        if (!email.match(text).hasMatch())
            return {};
        return QUrl(QStringLiteral("mailto:") + text, QUrl::StrictMode);
    }
    if (kind != QLatin1String("website") || text.contains(QRegularExpression(QStringLiteral("[\\s\\x00-\\x1f]"))))
        return {};
    static const QRegularExpression scheme(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:"));
    if (scheme.match(text).hasMatch() && !text.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
        && !text.startsWith(QLatin1String("https://"), Qt::CaseInsensitive))
        return {};
    const auto candidate = text.contains(QLatin1String("://")) ? text : QStringLiteral("https://") + text;
    const QUrl url(candidate, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {};
    return url;
}

QString PoiInterpretation::matchedAlternateName(const OsmAnd::Amenity &poi, const QString &title,
                                         const QString &query, bool complete)
{
    if (query.isEmpty())
        return {};
    const OsmAnd::CollatorStringMatcher matcher(query, complete ? OsmAnd::StringMatcherMode::CHECK_EQUALS_FROM_SPACE
                                                               : OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    if (matcher.matches(title))
        return {};
    if (matcher.matches(poi.nativeName))
        return poi.nativeName;
    auto locales = poi.localizedNames.keys();
    std::sort(locales.begin(), locales.end());
    for (const auto &locale : locales) {
        const auto name = poi.localizedNames.value(locale);
        if (matcher.matches(name))
            return name;
    }
    const auto values = poi.getDecodedValuesHash();
    auto keys = values.keys();
    std::sort(keys.begin(), keys.end());
    for (const auto &key : keys) {
        if (key == QLatin1String("alt_name") || key.startsWith(QLatin1String("alt_name:"))) {
            for (const auto &name : values.value(key).split(QLatin1Char(';'), Qt::SkipEmptyParts))
                if (const auto trimmed = name.trimmed(); matcher.matches(trimmed))
                    return trimmed;
        }
    }
    // ObfConstants: search additional IDs, ref, and name/brand tags, with
    // Android's exclusions for unrelated names and route display metadata.
    for (const auto &key : keys) {
        const bool excluded = key.startsWith(QLatin1String("route_name"))
            || key == QLatin1String("shield_stub_name") || key.startsWith(QLatin1String("tiger:"))
            || key.startsWith(QLatin1String("noname")) || key.startsWith(QLatin1String("name:etymology"))
            || key.startsWith(QLatin1String("artist_name")) || key.startsWith(QLatin1String("addr:"));
        const bool eligible = key == QLatin1String("ref") || key == QLatin1String("wikidata")
            || key == QLatin1String("route_id")
            || (!excluded && (key.contains(QLatin1String("name")) || key.contains(QLatin1String("brand"))));
        if (eligible && matcher.matches(values.value(key)))
            return values.value(key);
    }
    return {};
}

bool PoiInterpretation::matchesName(const OsmAnd::Amenity &poi, const QString &query, const QString &typeName)
{
    const OsmAnd::CollatorStringMatcher matcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    const auto matches = [&](const QString &value) {
        return matcher.matches(value) || (!typeName.isEmpty() && matcher.matches(typeName + QLatin1Char(' ') + value));
    };
    if (matches(poi.nativeName))
        return true;
    for (const auto &name : poi.localizedNames)
        if (matches(name))
            return true;
    const auto values = poi.getDecodedValuesHash();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.key() == QLatin1String("alt_name") || it.key().startsWith(QLatin1String("alt_name:"))) {
            const auto names = it.value().split(QLatin1Char(';'), Qt::SkipEmptyParts);
            for (const auto &name : names)
                if (matches(name.trimmed()))
                    return true;
        }
        // PoiUIFilter matches every decoded additional-info value, not just
        // fields indexed for ordinary search.
        if (matches(it.value()))
            return true;
    }
    return false;
}
