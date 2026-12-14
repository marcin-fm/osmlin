#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>

#include <optional>

namespace PluginFeedMapping {
QUrl downloadUrl(const QJsonObject &feed);
std::optional<QJsonArray> decode(const QByteArray &data, const QJsonObject &feed);
}
