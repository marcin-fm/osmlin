#include "PluginFeedMapping.h"

#include <QJsonDocument>

#include <algorithm>

namespace {
constexpr qsizetype maxFeedItems = 4096;

bool validMapping(const QJsonValue &mapping, int depth = 0)
{
    if (depth > 8)
        return false;
    if (mapping.isObject()) {
        const auto fields = mapping.toObject();
        return std::all_of(fields.begin(), fields.end(),
                           [depth](const auto &field) { return validMapping(field, depth + 1); });
    }
    if (mapping.isArray()) {
        const auto values = mapping.toArray();
        return std::all_of(values.begin(), values.end(),
                           [depth](const auto &value) { return validMapping(value, depth + 1); });
    }
    return true;
}

QJsonValue mapValue(const QJsonValue &mapping, const QJsonObject &item)
{
    if (mapping.isString()) {
        const auto key = mapping.toString();
        return item.value(key.mid(key.indexOf(u'@') + 1));
    }
    if (mapping.isObject()) {
        const auto fields = mapping.toObject();
        QJsonObject result;
        for (auto it = fields.begin(); it != fields.end(); ++it)
            result.insert(it.key(), mapValue(it.value(), item));
        return result;
    }
    if (mapping.isArray()) {
        QJsonArray result;
        for (const auto &value : mapping.toArray())
            result.append(mapValue(value, item));
        return result;
    }
    return mapping;
}
}

QUrl PluginFeedMapping::downloadUrl(const QJsonObject &feed)
{
    const QUrl url(feed.value(QStringLiteral("url")).toString(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))
        || feed.value(QStringLiteral("format")).toString().compare(u"json", Qt::CaseInsensitive) != 0
        || feed.value(QStringLiteral("items-path")).toString().isEmpty()
        || feed.value(QStringLiteral("mapping")).toObject().isEmpty())
        return {};
    return url;
}

std::optional<QJsonArray> PluginFeedMapping::decode(const QByteArray &data, const QJsonObject &feed)
{
    const auto document = QJsonDocument::fromJson(data);
    const auto items = document.object().value(feed.value(QStringLiteral("items-path")).toString());
    if (!items.isArray() || items.toArray().size() > maxFeedItems)
        return std::nullopt;
    const auto mapping = feed.value(QStringLiteral("mapping"));
    if (!validMapping(mapping))
        return std::nullopt;
    QJsonArray mapped;
    for (const auto &item : items.toArray()) {
        if (!item.isObject())
            return std::nullopt;
        mapped.append(mapValue(mapping, item.toObject()));
    }
    return mapped;
}
