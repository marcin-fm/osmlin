#include "MapRowPresentation.h"
#include "LocalMapOrder.h"

#include <QCoreApplication>
#include <QLocale>
#include <QStringList>

namespace MapRowPresentation {

QString sizeLabel(qint64 bytes, bool showZero)
{
    return (bytes > 0 || (showZero && bytes == 0)) ? QLocale().formattedDataSize(bytes) : QString();
}

QString typeLabel(const MapCatalog::Entry &entry)
{
    return entry.type == MapCatalog::Type::Standard ? QString() : MapCatalog::typeLabel(entry.type);
}

QString subName(const MapCatalog::Entry &entry)
{
    QStringList names;
    if (!entry.firstSubName.isEmpty())
        names.append(entry.firstSubName);
    if (!entry.secondSubName.isEmpty())
        names.append(entry.secondSubName);
    return names.join(QStringLiteral(" • "));
}

QString localGroup(const MapCatalog::Entry &entry, bool backedUp)
{
    QString group;
    switch (LocalMapOrder::groupFor(entry.type)) {
    case LocalMapOrder::Group::Standard: group = QCoreApplication::translate("MapDownloads", "Standard maps"); break;
    case LocalMapOrder::Group::Roads: group = QCoreApplication::translate("MapDownloads", "Roads only"); break;
    case LocalMapOrder::Group::Terrain: group = QCoreApplication::translate("MapDownloads", "Terrain"); break;
    case LocalMapOrder::Group::Nautical: group = QCoreApplication::translate("MapDownloads", "Nautical maps"); break;
    case LocalMapOrder::Group::Travel: group = QCoreApplication::translate("MapDownloads", "Wikipedia and travel maps"); break;
    case LocalMapOrder::Group::Stars: group = QCoreApplication::translate("MapDownloads", "Star maps"); break;
    case LocalMapOrder::Group::Fonts: group = QCoreApplication::translate("MapDownloads", "Fonts"); break;
    case LocalMapOrder::Group::Online: group = QCoreApplication::translate("MapDownloads", "Online maps"); break;
    case LocalMapOrder::Group::Tracks: group = QCoreApplication::translate("MapDownloads", "GPX tracks"); break;
    case LocalMapOrder::Group::Weather: group = QCoreApplication::translate("MapDownloads", "Weather forecasts"); break;
    case LocalMapOrder::Group::Voices: group = QCoreApplication::translate("MapDownloads", "Recorded voices"); break;
    case LocalMapOrder::Group::Unknown: break;
    }
    return backedUp ? QCoreApplication::translate("MapDownloads", "Backed up · %1").arg(group)
                    : QCoreApplication::translate("MapDownloads", "Installed · %1").arg(group);
}

}
