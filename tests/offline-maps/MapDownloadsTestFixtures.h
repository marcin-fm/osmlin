#pragma once

#include "fixtures/MapDownloadFixtures.h"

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

}
