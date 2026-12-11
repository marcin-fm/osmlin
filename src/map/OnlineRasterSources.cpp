#include <OsmAndCore/QtExtensions.h>

#include "OnlineRasterSources.h"

#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <OsmAndCore/Map/OnlineTileSources.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace {
constexpr qsizetype maxCatalogBytes = 512 * 1024;
constexpr qsizetype maxSources = 512;
constexpr int requestTimeout = 15000;
const auto sourceElement = QStringLiteral("tile_source");
const auto catalogElement = QStringLiteral("tile_sources");

class TileWebClient final : public OsmAnd::WebClient
{
public:
    explicit TileWebClient(const QString &referer)
        : WebClient(QLatin1String("osmlin"), 4, 1, false), m_referer(referer.toUtf8())
    {}

    QByteArray downloadData(const QString &url, OsmAnd::IWebClient::DataRequest &dataRequest,
                            const QString &userAgent) const override
    {
        QNetworkRequest request{QUrl(url)};
        request.setTransferTimeout(requestTimeout);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        if (!m_referer.isEmpty())
            request.setRawHeader("Referer", m_referer);
        return WebClient::downloadData(request, dataRequest, userAgent);
    }

private:
    const QByteArray m_referer;
};

bool safeRandoms(const QString &randoms)
{
    if (randoms.isEmpty())
        return true;
    static const QRegularExpression token(QStringLiteral("\\A[a-zA-Z0-9]{1,16}\\z"));
    static const QRegularExpression numericRange(QStringLiteral("\\A([0-9]{1,3})-([0-9]{1,3})\\z"));
    static const QRegularExpression letterRange(QStringLiteral("\\A(?:[a-z]-[a-z]|[A-Z]-[A-Z]|[a-z]-[A-Z])\\z"));
    // Bound the list the native provider allocates after expanding every range.
    constexpr qsizetype maxExpandedHosts = 4096;
    if (randoms.size() > 128)
        return false;
    const auto parts = randoms.split(u',');
    qsizetype expanded = 0;
    for (const auto &part : parts) {
        if (token.match(part).hasMatch()) {
            ++expanded;
        } else if (const auto range = numericRange.match(part); range.hasMatch()) {
            const int first = range.capturedView(1).toInt();
            const int last = range.capturedView(2).toInt();
            expanded += last > first ? last - first + 1 : 2;
        } else if (letterRange.match(part).hasMatch()) {
            // Ascending mixed-case ranges would expand through ASCII punctuation.
            const int first = part.at(0).unicode();
            const int last = part.at(2).unicode();
            expanded += last > first ? last - first + 1 : 2;
        } else {
            return false;
        }
        if (expanded > maxExpandedHosts)
            return false;
    }
    return true;
}

bool httpUrl(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http"));
}

bool androidBoolean(const QJsonValue &value)
{
    return value.isBool() ? value.toBool()
        : value.isString() && value.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
}

qint64 androidExpiration(const QJsonValue &value)
{
    const auto integer = value.toInteger(-1);
    if (integer != -1)
        return integer;

    // Android's optLong also accepts decimal strings and truncates fractions.
    bool parsed = false;
    const double number = value.isString() ? value.toString().toDouble(&parsed) : value.toDouble();
    if ((!value.isDouble() && !parsed) || !std::isfinite(number))
        return -1;
    if (number >= 0x1p63)
        return std::numeric_limits<qint64>::max();
    if (number <= -0x1p63)
        return std::numeric_limits<qint64>::min();
    return static_cast<qint64>(number);
}

std::shared_ptr<const OsmAnd::OnlineTileSources::Source> readSource(const QXmlStreamAttributes &attributes,
                                                                  std::optional<long> exactExpiration = std::nullopt)
{
    const auto name = attributes.value(QStringLiteral("name"));
    const auto rule = attributes.value(QStringLiteral("rule"));
    auto url = attributes.value(QStringLiteral("url_template")).toString();
    const auto randoms = attributes.value(QStringLiteral("randoms")).toString();
    const auto minutes = attributes.value(QStringLiteral("expiration_time_minutes")).toLongLong();
    const auto headerHasLineBreak = [&attributes](const QString &key) {
        const auto value = attributes.value(key);
        return value.contains(u'\r') || value.contains(u'\n');
    };
    if (name.trimmed().isEmpty() || name.size() > 128 || url.size() > 4096 || !safeRandoms(randoms)
        || minutes > std::numeric_limits<long>::max() / 60000
        || headerHasLineBreak(QStringLiteral("referer")) || headerHasLineBreak(QStringLiteral("user_agent"))
        || (!rule.isEmpty() && rule != QStringLiteral("template:1") && rule != QStringLiteral("wms_tile")))
        return {};

    OsmAnd::OnlineTileSources::normalizeUrl(url);
    if (url.contains(QStringLiteral("{rnd}")) && randoms.isEmpty())
        return {};
    for (const auto &placeholder : {QStringLiteral("{0}"), QStringLiteral("{1}"), QStringLiteral("{2}"),
                                    QStringLiteral("{q}"), QStringLiteral("{bbox}"), QStringLiteral("{bbox_3857}"),
                                    QStringLiteral("{rnd}")})
        url.replace(placeholder, QStringLiteral("1"));
    if (url.contains(u'{') || url.contains(u'}') || !httpUrl(QUrl(url, QUrl::StrictMode)))
        return {};

    const auto source = OsmAnd::OnlineTileSources::createTileSourceTemplate(attributes);
    if (!source || int(source->minZoom) < 0 || source->maxZoom < source->minZoom || int(source->maxZoom) > 30
        || source->tileSize < 64 || source->tileSize > 1024
        || source->bitDensity == 0 || source->bitDensity > 64)
        return {};
    // Android treats zero minutes as immediate expiration; the native parser
    // otherwise interprets it as never expiring.
    bool expirationValid = false;
    const auto expiration = attributes.value(QStringLiteral("expiration_time_minutes")).toLongLong(&expirationValid);
    if (expirationValid && expiration == 0)
        source->expirationTimeMillis = 0;
    if (exactExpiration)
        source->expirationTimeMillis = *exactExpiration;
    return source;
}
}

struct OnlineRasterSources::Definition
{
    QXmlStreamAttributes attributes;
    std::shared_ptr<const OsmAnd::OnlineTileSources::Source> source;
    QString pluginId;

    QString id() const
    {
        return pluginId.isEmpty() ? source->name
            : QStringLiteral("plugin:%1/%2").arg(pluginId, QString::fromLatin1(QUrl::toPercentEncoding(source->name)));
    }
};

OnlineRasterSources::OnlineRasterSources(QString path, QString cacheDirectory, QUrl catalog)
    : m_path(std::move(path)), m_cacheDirectory(std::move(cacheDirectory)), m_catalogUrl(std::move(catalog))
{
    QFile file(m_path);
    if (file.open(QIODevice::ReadOnly))
        m_installed = readCatalog(file.read(maxCatalogBytes + 1));
    m_rows = m_installed;
}

OnlineRasterSources::~OnlineRasterSources()
{
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
    }
}

int OnlineRasterSources::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant OnlineRasterSources::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const auto &entry = m_rows.at(index.row());
    if (role == SourceName)
        return entry->source->name;
    if (role == SourceId)
        return entry->id();
    if (role == Installed)
        return !entry->pluginId.isEmpty() || m_installed.contains(entry);
    return {};
}

QHash<int, QByteArray> OnlineRasterSources::roleNames() const
{
    return {{SourceName, "sourceName"}, {Installed, "installed"}, {SourceId, "sourceId"}};
}

QVariantList OnlineRasterSources::installedSources() const
{
    QVariantList result;
    for (const auto &entry : m_rows) {
        if (!entry->pluginId.isEmpty() || m_installed.contains(entry))
            result.append(QVariantMap{{QStringLiteral("id"), entry->id()},
                                      {QStringLiteral("name"), entry->source->name}});
    }
    return result;
}

void OnlineRasterSources::refresh()
{
    if (m_reply)
        return;
    m_response.clear();
    m_responseTooLarge = false;
    QNetworkRequest request(m_catalogUrl);
    request.setTransferTimeout(requestTimeout);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_network.get(request);
    m_reply->setReadBufferSize(64 * 1024);
    setError({});

    const auto consume = [this] {
        const auto bytes = m_reply->readAll();
        if (m_response.size() + bytes.size() > maxCatalogBytes) {
            m_responseTooLarge = true;
            m_reply->abort();
        } else {
            m_response.append(bytes);
        }
    };
    connect(m_reply, &QNetworkReply::readyRead, this, consume);
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        if (m_reply->bytesAvailable() && !m_responseTooLarge) {
            const auto bytes = m_reply->read(maxCatalogBytes + 1 - m_response.size());
            m_response.append(bytes);
        }
        auto *reply = std::exchange(m_reply, nullptr);
        reply->deleteLater();
        if (m_responseTooLarge || reply->error() != QNetworkReply::NoError) {
            setError(tr("Could not download the online map sources."));
            return;
        }
        auto catalog = readCatalog(m_response);
        if (catalog.isEmpty()) {
            setError(tr("No supported map sources were found in the online catalog."));
            return;
        }
        m_available = std::move(catalog);
        updateRows();
        setError({});
    });
}

bool OnlineRasterSources::install(const QString &name)
{
    const auto row = std::find_if(m_rows.cbegin(), m_rows.cend(), [&name](const auto &entry) {
        return entry->id() == name;
    });
    if (row == m_rows.cend())
        return false;
    if (!(*row)->pluginId.isEmpty() || m_installed.contains(*row))
        return true;
    auto installed = m_installed;
    installed.append(*row);
    if (!saveInstalled(installed)) {
        setError(tr("Could not save this online map source."));
        return false;
    }
    m_installed = std::move(installed);
    updateRows();
    setError({});
    return true;
}

std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider> OnlineRasterSources::provider(const QString &name)
{
    if (auto existing = m_providers.value(name).lock())
        return existing;
    const auto row = std::find_if(m_rows.cbegin(), m_rows.cend(), [this, &name](const auto &entry) {
        return entry->id() == name && (!entry->pluginId.isEmpty() || m_installed.contains(entry));
    });
    if (row == m_rows.cend())
        return {};
    const auto &source = (*row)->source;
    auto provider = std::make_shared<OsmAnd::OnlineRasterMapLayerProvider>(
        source, std::make_shared<TileWebClient>(source->referer));
    // Definitions don't share a cache, even when titles or source URLs change.
    const auto key = QCryptographicHash::hash((name + u'\n' + source->urlToLoad).toUtf8(),
                                               QCryptographicHash::Sha256).toHex();
    provider->setLocalCachePath(QDir(m_cacheDirectory).filePath(QString::fromLatin1(key)), false);
    m_providers.insert(name, provider);
    return provider;
}

QList<OnlineRasterSources::Source> OnlineRasterSources::readPluginSources(const QString &pluginId,
                                                                         const QJsonArray &items)
{
    if (items.isEmpty() || items.size() > maxSources)
        return {};
    QList<Source> result;
    QSet<QString> names;
    for (const auto &item : items) {
        const auto definition = item.toObject();
        std::optional<long> exactExpiration;
        // Android's SQL-backed source definitions may still carry an online
        // URL. Expose that URL through our isolated online cache; this does not
        // import or modify any separately stored Android SQLite tiles.
        if (definition.value(QStringLiteral("sql")).toBool()
            && definition.value(QStringLiteral("url")).toString().isEmpty())
            continue;
        QXmlStreamAttributes attributes;
        constexpr std::pair<const char *, const char *> sourceFields[] = {
                 {"name", "name"}, {"url", "url_template"}, {"minZoom", "min_zoom"},
                 {"maxZoom", "max_zoom"}, {"tileSize", "tile_size"}, {"bitDensity", "img_density"},
                 {"avgSize", "avg_img_size"}, {"ext", "ext"}, {"randoms", "randoms"}, {"rule", "rule"},
                 {"userAgent", "user_agent"}, {"referer", "referer"}, {"ellipsoid", "ellipsoid"},
                 {"inverted_y", "inverted_y"}};
        for (const auto &[json, xml] : sourceFields) {
            const auto value = definition.value(QString::fromLatin1(json));
            if (!value.isUndefined()) {
                const bool booleanField = qstrcmp(json, "ellipsoid") == 0 || qstrcmp(json, "inverted_y") == 0;
                attributes.append(QString::fromLatin1(xml), booleanField
                    ? (androidBoolean(value) ? QStringLiteral("true") : QStringLiteral("false"))
                    : value.toVariant().toString());
            }
        }
        if (androidBoolean(definition.value(QStringLiteral("timesupported")))) {
            const auto expiry = androidExpiration(definition.value(QStringLiteral("expire")));
            if ((expiry < -1 || expiry >= 3600000)
                && expiry >= std::numeric_limits<long>::min()
                && expiry <= std::numeric_limits<long>::max())
                exactExpiration = static_cast<long>(expiry);
            const auto minutes = expiry >= 3600000 ? expiry / 60000 : expiry;
            if (minutes >= 0)
                attributes.append(QStringLiteral("expiration_time_minutes"), QString::number(minutes));
        }
        const auto source = readSource(attributes, exactExpiration);
        if (!source || names.contains(source->name))
            continue;
        names.insert(source->name);
        result.append(std::make_shared<Definition>(Definition{std::move(attributes), source, pluginId}));
    }
    return result;
}

bool OnlineRasterSources::ownsSource(const QString &pluginId, const QString &sourceId) const
{
    const auto plugin = m_plugins.constFind(pluginId);
    return plugin != m_plugins.cend() && std::any_of(plugin->cbegin(), plugin->cend(), [&sourceId](const auto &entry) {
        return entry->id() == sourceId;
    });
}

void OnlineRasterSources::setPluginSources(const QString &pluginId, QList<Source> sources)
{
    for (const auto &source : m_plugins.take(pluginId))
        m_providers.remove(source->id());
    if (!sources.isEmpty())
        m_plugins.insert(pluginId, std::move(sources));
    updateRows();
}

QList<OnlineRasterSources::Source> OnlineRasterSources::readCatalog(const QByteArray &xml)
{
    if (xml.size() > maxCatalogBytes)
        return {};
    QXmlStreamReader reader(xml);
    // The catalog has no DTD. Check before parsing any user-provided definitions.
    while (!reader.atEnd() && !reader.isStartElement()) {
        if (reader.readNext() == QXmlStreamReader::DTD)
            return {};
    }
    if (reader.name() != catalogElement)
        return {};
    QList<Source> result;
    QSet<QString> seen;
    while (reader.readNextStartElement()) {
        if (reader.name() == sourceElement) {
            auto attributes = reader.attributes();
            if (const auto source = readSource(attributes); source
                && !source->name.startsWith(QStringLiteral("plugin:")) && !seen.contains(source->name)) {
                if (result.size() >= maxSources)
                    return {};
                seen.insert(source->name);
                result.append(std::make_shared<Definition>(Definition{std::move(attributes), source, {}}));
            }
        }
        reader.skipCurrentElement();
    }
    while (!reader.atEnd())
        reader.readNext();
    return reader.hasError() ? QList<Source>() : result;
}

bool OnlineRasterSources::saveInstalled(const QList<Source> &installed) const
{
    if (installed.size() > maxSources || !QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return false;
    QByteArray xml;
    QXmlStreamWriter writer(&xml);
    writer.writeStartDocument();
    writer.writeStartElement(catalogElement);
    for (const auto &item : installed) {
        writer.writeEmptyElement(sourceElement);
        writer.writeAttributes(item->attributes);
    }
    writer.writeEndDocument();
    QSaveFile file(m_path);
    return !writer.hasError() && xml.size() <= maxCatalogBytes && file.open(QIODevice::WriteOnly)
        && file.write(xml) == xml.size() && file.commit();
}

void OnlineRasterSources::updateRows()
{
    auto rows = m_installed;
    QSet<QString> seen;
    for (const auto &entry : m_installed)
        seen.insert(entry->source->name);
    for (const auto &entry : m_available) {
        if (!seen.contains(entry->source->name))
            rows.append(entry);
    }
    for (const auto &sources : std::as_const(m_plugins))
        rows.append(sources);
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
}

void OnlineRasterSources::setError(QString error)
{
    m_error = std::move(error);
    emit stateChanged();
}
