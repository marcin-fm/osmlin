#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>
#include <optional>

namespace AndroidTrackFilters {

std::optional<QVariantMap> decode(const QJsonArray &filters);
QJsonArray encode(const QVariantMap &criteria);

}
