#pragma once

#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapCatalog.h"

#include <QByteArray>
#include <QString>

namespace OfflineMapsTestFixtures {

inline const QString fileName = QStringLiteral("Monaco_europe.obf");
inline constexpr qint64 mapTimestamp = 1704067200000;

inline QByteArray mapWithDate(qint64 timestamp)
{
    // Matching version and versionConfirm wrap the OBF header.
    return QByteArray::fromHex("0802") + MapDownloadFixtures::obfDateField(timestamp)
        + QByteArray::fromHex("800202");
}

inline const QByteArray mapBytes = mapWithDate(mapTimestamp);

inline const QString archiveName = QStringLiteral("Monaco_europe_2.obf.zip");

inline QByteArray catalog(qsizetype zipSize = 100, qint64 timestamp = mapTimestamp,
                          qsizetype contentSize = mapBytes.size())
{
    return MapDownloadFixtures::archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\" description=\"Map &amp; guide\" contentSize=\""
        + QByteArray::number(contentSize) + "\" containerSize=\"" + QByteArray::number(zipSize)
        + "\" timestamp=\"" + QByteArray::number(timestamp) + "\"/>"
        "<region type=\"map\" name=\"Hidden_2.obf.zip\" isHidden=\"true\"/>"
        "<region type=\"srtmmap\" name=\"Terrain_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Old_1.obf.zip\"/>"
        "<region type=\"map\" name=\"../Escape_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "</osmand_regions>", true);
}

}
