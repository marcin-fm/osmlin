#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/CollatorStringMatcher.h>
#include <OsmAndCore/ICoreResourcesProvider.h>

#include "OsmPoiEdits.h"
#include "search/PoiConditions.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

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

bool validLocation(const QPointF &point)
{
    return std::isfinite(point.x()) && std::isfinite(point.y())
        && std::abs(point.x()) <= 180 && std::abs(point.y()) <= 90;
}

bool validTags(const QVariantMap &tags)
{
    static const QRegularExpression invalid(QStringLiteral("[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F\\x{FFFE}\\x{FFFF}]"));
    if (tags.size() > 100)
        return false;
    for (auto it = tags.cbegin(); it != tags.cend(); ++it) {
        const auto text = it.value().toString();
        if (it.key().isEmpty() || it.key().trimmed() != it.key() || it.key().size() > 255 || text.isEmpty()
            || it.key().contains(u'=') || it.key().contains(u'\n') || it.key().contains(u'\r')
            || text.size() > 255 || it.key().contains(invalid) || text.contains(invalid)
            || it.value().metaType() != QMetaType::fromType<QString>())
            return false;
    }
    return true;
}

QStringList changedTags(const QVariantMap &previous, const QVariantMap &current)
{
    QStringList changed;
    for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
        if (current.value(it.key()) != it.value())
            changed.append(it.key());
    }
    for (auto it = current.cbegin(); it != current.cend(); ++it) {
        if (!previous.contains(it.key()))
            changed.append(it.key());
    }
    changed.sort();
    return changed;
}

QByteArray json(const QVariantMap &tags)
{
    return QJsonDocument::fromVariant(tags).toJson(QJsonDocument::Compact);
}

void writeTag(QXmlStreamWriter &xml, const QString &key, const QString &value)
{
    xml.writeEmptyElement(QStringLiteral("tag"));
    xml.writeAttribute(QStringLiteral("k"), key);
    xml.writeAttribute(QStringLiteral("v"), value);
}

bool readRoot(QXmlStreamReader &xml, QLatin1StringView name)
{
    while (!xml.atEnd() && !xml.isStartElement()) {
        if (xml.readNext() == QXmlStreamReader::DTD)
            return false;
    }
    return xml.isStartElement() && xml.name() == name;
}

bool atDocumentEnd(QXmlStreamReader &xml)
{
    while (!xml.atEnd())
        xml.readNext();
    return !xml.hasError();
}

struct LiveNode {
    QPointF location;
    QVariantMap tags;
    qint64 version = 0;
};

LiveNode readNode(const QByteArray &body, qint64 id)
{
    QXmlStreamReader xml(body);
    if (!readRoot(xml, QLatin1StringView("osm")) || !xml.readNextStartElement() || xml.name() != u"node")
        return {};
    const auto attributes = xml.attributes();
    bool lonOk = false;
    bool latOk = false;
    const auto lon = attributes.value(u"lon").toDouble(&lonOk);
    const auto lat = attributes.value(u"lat").toDouble(&latOk);
    LiveNode node{{lon, lat}, {}, attributes.value(u"version").toLongLong()};
    if (attributes.value(u"id").toLongLong() != id || attributes.value(u"visible") == u"false"
        || !lonOk || !latOk || !validLocation(node.location) || node.version <= 0)
        return {};
    while (xml.readNextStartElement()) {
        if (xml.name() != u"tag")
            return {};
        const auto key = xml.attributes().value(u"k").toString();
        if (key.isEmpty() || node.tags.contains(key))
            return {};
        node.tags.insert(key, xml.attributes().value(u"v").toString());
        xml.skipCurrentElement();
    }
    if (xml.readNextStartElement() || !atDocumentEnd(xml))
        return {};
    return node;
}

bool confirmsChange(const QByteArray &body, qint64 id, qint64 priorVersion, bool deleting)
{
    QXmlStreamReader xml(body);
    if (!readRoot(xml, QLatin1StringView("diffResult")) || !xml.readNextStartElement() || xml.name() != u"node")
        return false;
    const auto attributes = xml.attributes();
    if (attributes.value(u"old_id").toLongLong() != id)
        return false;
    if (deleting) {
        if (attributes.hasAttribute(u"new_id") || attributes.hasAttribute(u"new_version"))
            return false;
    } else {
        const auto newId = attributes.value(u"new_id").toLongLong();
        const auto newVersion = attributes.value(u"new_version").toLongLong();
        if (newId <= 0 || (id > 0 && newId != id) || newVersion <= priorVersion)
            return false;
    }
    xml.skipCurrentElement();
    return !xml.readNextStartElement() && atDocumentEnd(xml);
}
}

OsmPoiEdits::OsmPoiEdits(const QString &path, OsmAccount *account, QUrl api)
    : m_account(account), m_api(std::move(api)), m_publishLock(path + QStringLiteral(".publish.lock"))
{
    m_publishLock.setStaleLockTime(0);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        fail(tr("Could not create the OpenStreetMap edits directory."));
        return;
    }
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QUuid::createUuid().toString());
    m_database.setDatabaseName(path);
    if (!m_database.open() || !QSqlQuery(m_database).exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS poi_edits (id INTEGER PRIMARY KEY, lon REAL NOT NULL, lat REAL NOT NULL, "
            "action TEXT NOT NULL, original BLOB NOT NULL, tags BLOB NOT NULL, "
            "publication_uncertain INTEGER NOT NULL DEFAULT 0)"))) {
        fail(tr("Could not open the OpenStreetMap edits database."));
        return;
    }
    const auto column = QStringLiteral("publication_uncertain");
    if (!m_database.record(QStringLiteral("poi_edits")).contains(column)
        && !QSqlQuery(m_database).exec(QStringLiteral(
            "ALTER TABLE poi_edits ADD COLUMN publication_uncertain INTEGER NOT NULL DEFAULT 0"))
        && !m_database.record(QStringLiteral("poi_edits")).contains(column)) {
        fail(tr("Could not update the OpenStreetMap edits database."));
        return;
    }
    m_ready = load();
}

OsmPoiEdits::~OsmPoiEdits()
{
    const auto connection = m_database.connectionName();
    m_database = {};
    if (!connection.isEmpty())
        QSqlDatabase::removeDatabase(connection);
}

bool OsmPoiEdits::load()
{
    QVariantList drafts;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT id, lon, lat, action, original, tags, publication_uncertain FROM poi_edits ORDER BY id DESC")))
        return fail(tr("Could not read the OpenStreetMap drafts."));
    while (query.next()) {
        const auto id = query.value(0).toLongLong();
        const QPointF location(query.value(1).toDouble(), query.value(2).toDouble());
        const auto action = query.value(3).toString();
        const auto original = QJsonDocument::fromJson(query.value(4).toByteArray());
        const auto tags = QJsonDocument::fromJson(query.value(5).toByteArray());
        if (!validLocation(location) || !original.isObject() || !tags.isObject()
            || !validTags(original.toVariant().toMap()) || !validTags(tags.toVariant().toMap())
            || (id < -1 ? action != u"create" : id <= 0 || (action != u"modify" && action != u"delete")))
            return fail(tr("An OpenStreetMap draft has invalid data."));
        drafts.append(QVariantMap{{"id", QString::number(id)}, {"location", location}, {"action", action},
                                  {"original", original.toVariant()}, {"tags", tags.toVariant()},
                                  {"changedTags", changedTags(original.toVariant().toMap(), tags.toVariant().toMap())},
                                  {"publicationUncertain", query.value(6).toBool()}});
    }
    if (query.lastError().isValid())
        return fail(tr("Could not read the OpenStreetMap drafts."));
    m_drafts = std::move(drafts);
    emit draftsChanged();
    return true;
}

QVariantList OsmPoiEdits::types() const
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

QVariantMap OsmPoiEdits::typeTags(const QString &type) const
{
    return catalog().types.value(type);
}

QVariantMap OsmPoiEdits::describe(const OsmAnd::Amenity &poi)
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

QVariantMap OsmPoiEdits::details(const OsmAnd::Amenity &poi)
{
    auto result = describe(poi);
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

QUrl OsmPoiEdits::contactUrl(const QString &kind, const QString &value)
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

QString OsmPoiEdits::matchedAlternateName(const OsmAnd::Amenity &poi, const QString &title,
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

bool OsmPoiEdits::matchesName(const OsmAnd::Amenity &poi, const QString &query, const QString &typeName)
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

QVariantMap OsmPoiEdits::draft(const QString &id) const
{
    const auto match = std::find_if(m_drafts.cbegin(), m_drafts.cend(), [&id](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == id;
    });
    return match == m_drafts.cend() ? QVariantMap{} : match->toMap();
}

bool OsmPoiEdits::save(const QVariantMap &source, const QVariantMap &tags)
{
    if (tags.isEmpty() || !validTags(tags))
        return fail(tr("Enter at least one valid OpenStreetMap tag. Keys and values can contain up to 255 characters."));
    return store(source, tags, false);
}

bool OsmPoiEdits::markDeleted(const QVariantMap &source)
{
    return store(source, {}, true);
}

bool OsmPoiEdits::store(const QVariantMap &source, const QVariantMap &tags, bool deleting)
{
    if (!m_ready)
        return fail(tr("The OpenStreetMap edits database is unavailable."));
    const auto idText = source.value(QStringLiteral("id")).toString();
    if (!idText.isEmpty() && idText == publishingId())
        return fail(tr("This OpenStreetMap draft is being published."));
    bool ok = false;
    qint64 id = idText.toLongLong(&ok);
    if ((!idText.isEmpty() && (!ok || id == 0 || id == -1)) || (deleting && !ok))
        return fail(tr("Invalid OpenStreetMap node ID."));
    if (deleting && id < -1)
        return discard(idText);

    const auto previous = draft(idText);
    if (previous.value(QStringLiteral("publicationUncertain")).toBool())
        return fail(tr("Check the previous publication before changing this draft."));
    if (id < -1 && previous.isEmpty())
        return fail(tr("This OpenStreetMap draft no longer exists."));
    const auto position = previous.value(QStringLiteral("location"), source.value(QStringLiteral("location")));
    const auto location = position.toPointF();
    if (!position.canConvert<QPointF>() || !validLocation(location))
        return fail(tr("Invalid OpenStreetMap node location."));
    const auto original = previous.value(QStringLiteral("original"), id > 0 ? source.value(QStringLiteral("tags"))
                                                                            : QVariantMap{}).toMap();
    if (!validTags(original) || (id > 0 && original.isEmpty()))
        return fail(tr("The mapped point does not contain editable tags."));
    if (!deleting && id > 0 && tags == original)
        return previous.isEmpty() || discard(idText);

    QSqlQuery query(m_database);
    // Allocate and write a new draft in one statement, even with multiple osmlin windows open.
    if (id == 0) {
        query.prepare(QStringLiteral("INSERT INTO poi_edits (id, lon, lat, action, original, tags) SELECT min(-1, lowest) - 1, "
                                     "?, ?, 'create', ?, ? FROM (SELECT coalesce(min(id), -1) AS lowest FROM poi_edits) "
                                     "WHERE lowest > ?"));
        query.addBindValue(location.x());
        query.addBindValue(location.y());
        query.addBindValue(json(original));
        query.addBindValue(json(tags));
        query.addBindValue(std::numeric_limits<qint64>::min());
    } else {
        query.prepare(QStringLiteral("INSERT INTO poi_edits (id, lon, lat, action, original, tags) VALUES (?, ?, ?, ?, ?, ?) "
                                     "ON CONFLICT(id) DO UPDATE SET action=excluded.action, tags=excluded.tags "
                                     "WHERE publication_uncertain = 0"));
        query.addBindValue(id);
        query.addBindValue(location.x());
        query.addBindValue(location.y());
        query.addBindValue(deleting ? QStringLiteral("delete") : id < 0 ? QStringLiteral("create") : QStringLiteral("modify"));
        query.addBindValue(json(original));
        query.addBindValue(json(deleting ? original : tags));
    }
    if (!query.exec() || query.numRowsAffected() != 1)
        return fail(tr("Could not save the OpenStreetMap draft."));
    setError({});
    return load();
}

bool OsmPoiEdits::discard(const QString &id)
{
    if (!m_ready || draft(id).isEmpty())
        return fail(tr("This OpenStreetMap draft no longer exists."));
    if (m_publishLock.isLocked() || !m_publishLock.tryLock(0))
        return fail(tr("An OpenStreetMap draft is being published."));
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM poi_edits WHERE id = ?"));
    query.addBindValue(id.toLongLong());
    const bool removed = query.exec() && query.numRowsAffected() == 1;
    m_publishLock.unlock();
    if (!removed)
        return fail(tr("Could not discard the OpenStreetMap draft."));
    setError({});
    return load();
}

bool OsmPoiEdits::exportBackup(const QUrl &destination)
{
    if (!m_ready || m_drafts.isEmpty() || !destination.isLocalFile())
        return fail(tr("Choose a local file and at least one OpenStreetMap draft to export."));
    QJsonArray items;
    for (const auto &item : m_drafts) {
        const auto draft = item.toMap();
        const auto location = draft.value(QStringLiteral("location")).toPointF();
        const QJsonObject entity{{"id", draft.value(QStringLiteral("id")).toString().toLongLong()},
                                 {"lat", location.y()}, {"lon", location.x()},
                                 {"type", QStringLiteral("NODE")},
                                 {"action", draft.value(QStringLiteral("action")).toString()},
                                 {"tags", QJsonObject::fromVariantMap(draft.value(QStringLiteral("tags")).toMap())}};
        items.append(QJsonObject{{"entity", entity},
                                 {"original", QJsonObject::fromVariantMap(draft.value(QStringLiteral("original")).toMap())},
                                 {"publicationUncertain", draft.value(QStringLiteral("publicationUncertain")).toBool()}});
    }
    QSaveFile file(destination.toLocalFile());
    if (!file.open(QIODevice::WriteOnly))
        return fail(file.errorString());
    const auto data = QJsonDocument(QJsonObject{{"items", items}}).toJson();
    if (file.write(data) != data.size() || !file.commit())
        return fail(tr("Could not write the OpenStreetMap drafts backup."));
    setError({});
    return true;
}

bool OsmPoiEdits::exportChanges(const QUrl &destination)
{
    if (m_drafts.isEmpty() || !destination.isLocalFile())
        return fail(tr("Choose a local file and at least one OpenStreetMap draft to export."));
    QSaveFile file(destination.toLocalFile());
    if (!file.open(QIODevice::WriteOnly))
        return fail(file.errorString());
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("osmChange"));
    xml.writeAttribute(QStringLiteral("generator"), QStringLiteral("osmlin"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("0.6"));
    for (const auto &action : {QStringLiteral("create"), QStringLiteral("modify"), QStringLiteral("delete")}) {
        xml.writeStartElement(action);
        for (const auto &item : m_drafts) {
            const auto draft = item.toMap();
            if (draft.value(QStringLiteral("action")).toString() != action)
                continue;
            const auto location = draft.value(QStringLiteral("location")).toPointF();
            xml.writeStartElement(QStringLiteral("node"));
            xml.writeAttribute(QStringLiteral("id"), draft.value(QStringLiteral("id")).toString());
            xml.writeAttribute(QStringLiteral("lat"), QString::number(location.y(), 'g', 16));
            xml.writeAttribute(QStringLiteral("lon"), QString::number(location.x(), 'g', 16));
            xml.writeAttribute(QStringLiteral("version"), QStringLiteral("1"));
            const auto tags = draft.value(QStringLiteral("tags")).toMap();
            for (auto it = tags.cbegin(); it != tags.cend(); ++it)
                writeTag(xml, it.key(), it.value().toString());
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || !file.commit())
        return fail(tr("Could not write the OpenStreetMap changes file."));
    setError({});
    return true;
}

bool OsmPoiEdits::publish(const QString &id, const QString &comment, bool checkedPreviousAttempt)
{
    return publishChecked(id, comment, checkedPreviousAttempt, nullptr);
}

bool OsmPoiEdits::publishIfUnchanged(const QString &id, const QString &comment, const QVariantMap &expected)
{
    return publishChecked(id, comment, false, &expected);
}

bool OsmPoiEdits::publishChecked(const QString &id, const QString &comment, bool checkedPreviousAttempt,
                                 const QVariantMap *expected)
{
    const auto description = comment.trimmed();
    if (!m_ready || !publishingId().isEmpty())
        return fail(tr("Another OpenStreetMap edit is in progress or the drafts are unavailable."));
    if (description.isEmpty() || !validTags({{QStringLiteral("comment"), description}}))
        return fail(tr("Enter a changeset comment of up to 255 characters."));

    QNetworkRequest authorized;
    if (!m_account || !m_account->authorize(authorized, "write_api"))
        return fail(tr("Sign in to OpenStreetMap to publish POI changes."));
    if (!m_publishLock.tryLock(0))
        return fail(tr("Another OpenStreetMap edit is in progress."));
    if (!load()) {
        m_publishLock.unlock();
        return false;
    }

    const auto entry = draft(id);
    if (expected && entry != *expected) {
        m_publishLock.unlock();
        return fail(tr("Draft changed after selection. Review it before publishing."));
    }
    if (entry.isEmpty() || (entry.value(QStringLiteral("publicationUncertain")).toBool() && !checkedPreviousAttempt)) {
        m_publishLock.unlock();
        return fail(entry.isEmpty() ? tr("This OpenStreetMap draft no longer exists.")
                                    : tr("Check OpenStreetMap for the previous change before retrying."));
    }
    m_publish.draft = entry;
    m_conflict.clear();
    m_publish.tags = entry.value(QStringLiteral("tags")).toMap();
    m_publish.location = entry.value(QStringLiteral("location")).toPointF();
    m_publish.request = authorized;
    m_publicationStatus = tr("Publishing to OpenStreetMap…");
    setError({});
    emit publicationChanged();

    if (id.toLongLong() < 0) {
        openChangeset(description);
    } else {
        request("GET", QStringLiteral("node/") + id, {}, [this, id, description](int status, const QByteArray &body) {
            const auto node = status == 200 ? readNode(body, id.toLongLong()) : LiveNode{};
            if (node.version <= 0) {
                finishPublish(tr("Could not load the current OpenStreetMap node. Your draft was kept."), false);
                return;
            }
            const auto editedTags = m_publish.tags;
            const auto originalTags = m_publish.draft.value(QStringLiteral("original")).toMap();
            if (m_publish.draft.value(QStringLiteral("action")).toString() == u"modify") {
                for (const auto &key : m_publish.draft.value(QStringLiteral("changedTags")).toStringList()) {
                    if (node.tags.value(key) != originalTags.value(key)
                        && node.tags.value(key) != editedTags.value(key)) {
                        m_conflict = {{QStringLiteral("id"), id}, {QStringLiteral("key"), key},
                                      {QStringLiteral("original"), originalTags},
                                      {QStringLiteral("local"), editedTags},
                                      {QStringLiteral("server"), node.tags}};
                        finishPublish(tr("The OpenStreetMap tag '%1' changed since this draft was created. "
                                         "Your draft was kept; review the current node before editing it.").arg(key), false);
                        return;
                    }
                }
            }
            m_publish.tags = node.tags;
            m_publish.location = node.location;
            m_publish.version = node.version;
            if (m_publish.draft.value(QStringLiteral("action")).toString() == u"modify") {
                for (const auto &key : m_publish.draft.value(QStringLiteral("changedTags")).toStringList()) {
                    if (editedTags.contains(key))
                        m_publish.tags.insert(key, editedTags.value(key));
                    else
                        m_publish.tags.remove(key);
                }
            }
            openChangeset(description);
        });
    }
    return true;
}

bool OsmPoiEdits::resolveConflict(bool keepLocal)
{
    if (m_conflict.isEmpty() || !publishingId().isEmpty())
        return false;
    const auto id = m_conflict.value(QStringLiteral("id")).toString();
    if (!m_publishLock.tryLock(0))
        return fail(tr("Another OpenStreetMap edit is in progress."));
    const auto original = m_conflict.value(QStringLiteral("original")).toMap();
    const auto local = m_conflict.value(QStringLiteral("local")).toMap();
    const auto server = m_conflict.value(QStringLiteral("server")).toMap();
    const auto key = m_conflict.value(QStringLiteral("key")).toString();
    auto rebased = original;
    auto merged = local;
    if (server.contains(key))
        rebased.insert(key, server.value(key));
    else
        rebased.remove(key);
    if (!keepLocal) {
        if (server.contains(key))
            merged.insert(key, server.value(key));
        else
            merged.remove(key);
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE poi_edits SET original = ?, tags = ? "
                                 "WHERE id = ? AND action = 'modify' AND original = ? AND tags = ? "
                                 "AND publication_uncertain = 0"));
    query.addBindValue(json(rebased));
    query.addBindValue(json(merged));
    query.addBindValue(id.toLongLong());
    query.addBindValue(json(original));
    query.addBindValue(json(local));
    const bool saved = query.exec() && query.numRowsAffected() == 1;
    m_publishLock.unlock();
    if (!saved)
        return fail(tr("The draft changed. Publish it again to review the current conflict."));
    m_conflict.clear();
    setError({});
    emit publicationChanged();
    return load();
}

void OsmPoiEdits::openChangeset(const QString &comment)
{
    QByteArray body;
    QXmlStreamWriter xml(&body);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("osm"));
    xml.writeStartElement(QStringLiteral("changeset"));
    writeTag(xml, QStringLiteral("comment"), comment);
    writeTag(xml, QStringLiteral("created_by"), QStringLiteral("osmlin"));
    xml.writeEndDocument();
    request("PUT", QStringLiteral("changeset/create"), body, [this](int status, const QByteArray &response) {
        m_publish.changeset = status == 200 ? response.trimmed().toLongLong() : 0;
        if (m_publish.changeset <= 0)
            finishPublish(tr("Could not open an OpenStreetMap changeset. Your draft was kept."), false);
        else
            uploadChange();
    });
}

bool OsmPoiEdits::setUncertain(bool uncertain)
{
    const auto draft = m_publish.draft;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("UPDATE poi_edits SET publication_uncertain = ? "
                                 "WHERE id = ? AND action = ? AND lon = ? AND lat = ? AND original = ? AND tags = ?"));
    query.addBindValue(uncertain);
    query.addBindValue(publishingId().toLongLong());
    query.addBindValue(draft.value(QStringLiteral("action")));
    const auto location = draft.value(QStringLiteral("location")).toPointF();
    query.addBindValue(location.x());
    query.addBindValue(location.y());
    query.addBindValue(json(draft.value(QStringLiteral("original")).toMap()));
    query.addBindValue(json(draft.value(QStringLiteral("tags")).toMap()));
    return query.exec() && query.numRowsAffected() == 1;
}

void OsmPoiEdits::uploadChange()
{
    const auto id = publishingId();
    const auto action = m_publish.draft.value(QStringLiteral("action")).toString();
    QByteArray body;
    QXmlStreamWriter xml(&body);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("osmChange"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("0.6"));
    xml.writeAttribute(QStringLiteral("generator"), QStringLiteral("osmlin"));
    xml.writeStartElement(action);
    xml.writeStartElement(QStringLiteral("node"));
    xml.writeAttribute(QStringLiteral("id"), id);
    xml.writeAttribute(QStringLiteral("lat"), QString::number(m_publish.location.y(), 'g', 16));
    xml.writeAttribute(QStringLiteral("lon"), QString::number(m_publish.location.x(), 'g', 16));
    xml.writeAttribute(QStringLiteral("changeset"), QString::number(m_publish.changeset));
    if (m_publish.version > 0)
        xml.writeAttribute(QStringLiteral("version"), QString::number(m_publish.version));
    for (auto it = m_publish.tags.cbegin(); it != m_publish.tags.cend(); ++it)
        writeTag(xml, it.key(), it.value().toString());
    xml.writeEndDocument();

    // A lost response can mean the server applied the change. Persist that possibility before sending.
    if (xml.hasError() || !setUncertain(true)) {
        closeChangeset(tr("The draft changed or could not be saved. No node was uploaded."));
        return;
    }
    request("POST", QStringLiteral("changeset/%1/upload").arg(m_publish.changeset), body,
            [this, id, action](int status, const QByteArray &response) {
        if (status == 200 && confirmsChange(response, id.toLongLong(), m_publish.version, action == u"delete")) {
            closeChangeset({}, true);
        } else if (status >= 400 && status < 500 && status != 408
                   && (m_publish.draft.value(QStringLiteral("publicationUncertain")).toBool() || setUncertain(false))) {
            closeChangeset(tr("OpenStreetMap rejected this attempt (HTTP %1). Your draft was kept.").arg(status));
        } else {
            closeChangeset(tr("Could not confirm publication. Check OpenStreetMap before retrying this draft."));
        }
    });
}

void OsmPoiEdits::closeChangeset(QString message, bool published)
{
    request("PUT", QStringLiteral("changeset/%1/close").arg(m_publish.changeset), {},
            [this, message = std::move(message), published](int status, const QByteArray &) {
        if (status != 200 && status != 204) {
            const auto closeError = tr("Could not close OpenStreetMap changeset %1.").arg(m_publish.changeset);
            finishPublish(message.isEmpty() ? closeError : message + u' ' + closeError, published);
        } else {
            finishPublish(message, published);
        }
    });
}

void OsmPoiEdits::finishPublish(const QString &message, bool published)
{
    const auto id = publishingId();
    auto error = message;
    bool removed = false;
    if (published) {
        QSqlQuery query(m_database);
        query.prepare(QStringLiteral("DELETE FROM poi_edits WHERE id = ? AND publication_uncertain = 1"));
        query.addBindValue(id.toLongLong());
        removed = query.exec() && query.numRowsAffected() == 1;
        if (!removed) {
            const auto localError = tr("The node was published, but its local draft could not be removed.");
            error = error.isEmpty() ? localError : localError + u' ' + error;
        }
    }
    m_publish = {};
    m_publishLock.unlock();
    m_publicationStatus = published ? tr("Published to OpenStreetMap.") : QString{};
    if (load())
        setError(error);
    const auto publicationError = m_error;
    emit publicationChanged();
    emit publicationFinished(id, published, removed, publicationError);
}

void OsmPoiEdits::request(const QByteArray &method, const QString &path, const QByteArray &body,
                          std::function<void(int, const QByteArray &)> finished)
{
    auto request = m_publish.request;
    request.setUrl(m_api.resolved(QUrl(path)));
    request.setRawHeader("User-Agent", "osmlin");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    if (!body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("text/xml; charset=utf-8"));
    auto *reply = m_network.sendCustomRequest(request, method, body);
    constexpr qsizetype maxBytes = 256 * 1024;
    reply->setReadBufferSize(maxBytes);
    auto response = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, response] {
        response->append(reply->readAll());
        if (response->size() > maxBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [reply, response, finished = std::move(finished)] {
        response->append(reply->readAll());
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool valid = response->size() <= maxBytes
            && (reply->error() == QNetworkReply::NoError || status >= 400);
        reply->deleteLater();
        finished(valid ? status : 0, *response);
    });
}

bool OsmPoiEdits::fail(const QString &message)
{
    setError(message);
    return false;
}

void OsmPoiEdits::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}
