#pragma once

#include <QJsonObject>
#include <QLocale>

namespace PluginPackageInternal {
constexpr qint64 maxPackageBytes = 1024 * 1024 * 1024;

inline QString localized(const QJsonValue &value)
{
    const auto names = value.toObject();
    const auto language = QLocale().name().section(u'_', 0, 0);
    const auto translation = names.value(language).toString();
    return translation.isEmpty() ? names.value(QString()).toString() : translation;
}
}
