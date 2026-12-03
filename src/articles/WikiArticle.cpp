#include <OsmAndCore/QtExtensions.h>

#include "WikiArticle.h"
#include "OfflineArticleText.h"
#include "map/MapLabelPreferences.h"

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/IObfsCollection.h>
#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/Utilities.h>
#include <QGeoCoordinate>
#include <QRegularExpression>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <limits>

namespace {
const auto wikiCategory = QStringLiteral("osmwiki");
const auto english = QStringLiteral("en");
const auto content = QStringLiteral("content");
const auto description = QStringLiteral("description");
const auto wikiLanguageTag = QStringLiteral("wiki_lang:");

struct Reference {
    QString language;
    QString title;
};

Reference parseReference(const QString &value)
{
    const auto text = value.trimmed();
    Reference reference;
    if (text.startsWith(QLatin1String("https://")) || text.startsWith(QLatin1String("http://"))) {
        const QUrl url(text, QUrl::StrictMode);
        static const QRegularExpression host(QStringLiteral(R"(^([a-z0-9-]+)(?:\.m)?\.wikipedia\.org$)"));
        const auto match = host.match(url.host());
        if (!url.isValid() || !match.hasMatch() || !url.userInfo().isEmpty()
            || !url.path().startsWith(QLatin1String("/wiki/")))
            return {};
        reference = {match.captured(1), url.path(QUrl::FullyDecoded).mid(6)};
    } else {
        const auto separator = text.indexOf(QLatin1Char(':'));
        if (separator <= 0)
            return {};
        reference = {text.left(separator).toLower(), text.mid(separator + 1).section(QLatin1Char('#'), 0, 0)};
    }

    static const QRegularExpression language(QStringLiteral("^[a-z][a-z0-9-]{0,14}$"));
    if (!language.match(reference.language).hasMatch())
        return {};
    reference.title.replace(QLatin1Char('_'), QLatin1Char(' '));
    reference.title = reference.title.simplified();
    return reference;
}
}

QString WikiArticle::linkedTitle(const QString &reference)
{
    return parseReference(reference).title;
}

QVariantList WikiArticle::overlayLanguages()
{
    const auto provider = OsmAnd::getCoreResourcesProvider();
    if (!provider)
        return {};
    static const auto languages = [provider] {
        QVariantList result;
        QXmlStreamReader xml(provider->getResource(QStringLiteral("poi/poi_types.xml")));
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != u"poi_additional")
                continue;
            const auto tag = xml.attributes().value(u"tag");
            if (!tag.startsWith(wikiLanguageTag))
                continue;
            const auto id = tag.sliced(wikiLanguageTag.size()).toString();
            result.append(QVariantMap{{QStringLiteral("id"), id},
                                      {QStringLiteral("name"), MapLabelPreferences::languageName(id)}});
        }
        std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
            return QString::localeAwareCompare(left.toMap().value(QStringLiteral("name")).toString(),
                                               right.toMap().value(QStringLiteral("name")).toString()) < 0;
        });
        return result;
    }();
    return languages;
}

bool WikiArticle::matchesOverlayLanguages(const OsmAnd::Amenity &amenity, const QStringList &languages)
{
    return std::any_of(languages.cbegin(), languages.cend(), [&amenity](const QString &language) {
        return amenity.getDecodedValue(wikiLanguageTag + language) == QLatin1String("yes")
            || !amenity.getDecodedValue(content + QLatin1Char(':') + language).isEmpty()
            || !amenity.getDecodedValue(description + QLatin1Char(':') + language).isEmpty()
            || (language == english && (!amenity.getDecodedValue(content).isEmpty()
                                        || !amenity.getDecodedValue(description).isEmpty()));
    });
}

WikiArticle::Article WikiArticle::fromTags(const QHash<QString, QString> &tags,
                                         const QHash<QString, QString> &names,
                                         const QString &title, const QString &preferredLanguage)
{
    const auto tagFor = [](const QString &key, const QString &language) {
        return key + QLatin1Char(':') + language;
    };
    QStringList languages;
    QString longestLanguage;
    qsizetype longestSize = 0;
    auto keys = tags.keys();
    keys.sort();
    for (const auto &key : keys) {
        const auto parts = key.split(QLatin1Char(':'));
        if (parts.size() > 2 || (parts.first() != content && parts.first() != description))
            continue;
        const auto language = parts.size() == 1 ? english : parts.last();
        const auto &value = tags.value(key);
        if (language.isEmpty() || value.trimmed().isEmpty())
            continue;
        if (!languages.contains(language))
            languages.append(language);
        if (parts.first() == content && value.size() > longestSize) {
            longestLanguage = language;
            longestSize = value.size();
        }
    }

    Article result;
    for (const auto &language : std::as_const(languages)) {
        auto body = tags.value(tagFor(content, language));
        if (body.isEmpty())
            body = tags.value(tagFor(description, language));
        if (language == english && body.isEmpty()) {
            body = tags.value(description);
            if (body.isEmpty())
                body = tags.value(content);
        }
        const auto plain = OfflineArticleText::plainText(body);
        if (!plain.isEmpty())
            result.translations.insert(language, {names.value(language, title), plain,
                                                   OfflineArticleText::sections(body),
                                                   OfflineArticleText::links(body, QStringLiteral("https://%1.wikipedia.org/").arg(language)),
                                                   OfflineArticleText::imageCount(body),
                                                   OfflineArticleText::images(body)});
    }

    if (result.translations.contains(preferredLanguage)
        && !tags.value(tagFor(content, preferredLanguage)).isEmpty()) {
        result.language = preferredLanguage;
    } else if (result.translations.contains(english)) {
        result.language = english;
    } else if (result.translations.contains(longestLanguage)) {
        result.language = longestLanguage;
    } else {
        languages.sort();
        for (const auto &language : languages) {
            if (result.translations.contains(language)) {
                result.language = language;
                break;
            }
        }
    }
    return result;
}

WikiArticle::Article WikiArticle::find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                                      const QPointF &location, const QString &title, const QString &language,
                                      const QString &reference,
                                      const std::shared_ptr<const OsmAnd::IQueryController> &controller)
{
    constexpr double radius = 150;
    if (!collection || !QGeoCoordinate(location.y(), location.x()).isValid()
        || (controller && controller->isAborted()))
        return {};

    const auto origin = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const auto bounds = OsmAnd::Utilities::boundingBox31FromAreaInMeters(radius, origin);
    const auto clamp = [](qint64 value) {
        return int(std::clamp<qint64>(value, 0, std::numeric_limits<qint32>::max()));
    };
    const OsmAnd::AreaI area(clamp(bounds.top()), clamp(bounds.left()),
                            clamp(bounds.bottom()), clamp(bounds.right()));
    const auto data = collection->obtainDataInterface(
        &area, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel, OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::POI));
    const QHash<QString, QStringList> categories{{wikiCategory, {}}};
    Article best;
    const auto link = parseReference(reference);
    const bool hasLink = !link.title.isEmpty();
    const auto &wantedTitle = hasLink ? link.title : title;
    const auto &wantedLanguage = hasLink ? link.language : language;
    double bestDistance = hasLink ? std::numeric_limits<double>::infinity() : radius;
    const auto visit =
        [&](const std::shared_ptr<const OsmAnd::Amenity> &poi) {
            const auto distance = OsmAnd::Utilities::distance31(origin, poi->position31);
            if (distance > bestDistance)
                return false;
            const auto nameMatches = [&wantedTitle](const QString &name) {
                return !wantedTitle.isEmpty() && wantedTitle.compare(name, Qt::CaseInsensitive) == 0;
            };
            if (!nameMatches(poi->nativeName)
                && !std::any_of(poi->localizedNames.cbegin(), poi->localizedNames.cend(), nameMatches))
                return false;
            auto article = fromTags(poi->getDecodedValuesHash(), poi->localizedNames,
                                    poi->getName(wantedLanguage, false), wantedLanguage);
            if (hasLink) {
                if (!article.translations.contains(wantedLanguage))
                    return false;
                article.language = wantedLanguage;
            }
            if (!article.translations.isEmpty()) {
                best = std::move(article);
                bestDistance = distance;
            }
            return false;
        };
    if (hasLink) {
        data->scanAmenitiesByName(wantedTitle, nullptr, &origin, nullptr, nullptr, &categories, nullptr, visit,
                                  controller);
    } else {
        data->loadAmenities(nullptr, &area, nullptr, OsmAnd::InvalidZoomLevel, &categories, nullptr, visit,
                            controller);
    }
    if (controller && controller->isAborted())
        return {};
    return best;
}
