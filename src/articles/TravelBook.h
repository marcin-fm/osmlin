#pragma once

#include <QFileInfo>
#include <QHash>
#include <QUrl>

namespace TravelBook {
inline const auto english = QStringLiteral("en");

inline QString localBookPath(const QUrl &url)
{
    if (!url.isLocalFile())
        return {};
    const QFileInfo file(url.toLocalFile());
    if (!file.isFile() || !file.isReadable()
        || !file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
        return {};
    return file.canonicalFilePath();
}

inline QString tagValue(const QHash<QString, QString> &tags, const QString &tag, const QString &language)
{
    auto value = tags.value(tag + QLatin1Char(':') + language);
    if (value.isEmpty() && language == english)
        value = tags.value(tag);
    return value;
}
}
