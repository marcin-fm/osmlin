#pragma once

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>

#include <QSet>
#include <QStringList>

// Android's additional-info map is keyed by OBF subtype name, not tagName.
inline QString poiRemainingName(const QString &name, const QList<OsmAnd::Amenity::DecodedValue> &values)
{
    QSet<QString> keys;
    for (const auto &entry : values) {
        if (entry.declaration && !entry.value.isNull())
            keys.insert(entry.declaration->name);
    }
    QStringList remaining;
    for (const auto &word : name.split(u' ', Qt::SkipEmptyParts)) {
        auto key = word.toLower();
        key.replace(u':', u'_');
        if (!keys.contains(key))
            remaining.append(word);
    }
    return remaining.join(u' ');
}
