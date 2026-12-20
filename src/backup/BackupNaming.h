#pragma once

#include <QString>

namespace BackupNaming {
inline QString favoriteGroupFilename(const QString &group)
{
    if (group.isEmpty())
        return QStringLiteral("favorites.gpx");
    auto encoded = group;
    if (encoded.contains(u'/'))
        encoded.replace(u'/', QStringLiteral("_%_"));
    else
        encoded.replace(u':', QStringLiteral("_-_"));
    return QStringLiteral("favorites-%1.gpx").arg(encoded);
}


}
