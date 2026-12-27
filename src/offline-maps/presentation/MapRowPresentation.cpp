#include "MapRowPresentation.h"
#include "LocalMapOrder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QStringList>
#include <QTextDocument>
#include <QUrl>

namespace MapRowPresentation {

QString displayDescription(const QString &regionId, const QString &description)
{
    if (description.isEmpty() || !regionId.startsWith(QLatin1String("plugin:")))
        return description;

    // Android plugin descriptions contain HTML. The Linux labels show plain
    // text, and reading a description must not load its embedded resources.
    class DescriptionDocument final : public QTextDocument {
        QVariant loadResource(int, const QUrl &) override { return {}; }
    } document;
    document.setHtml(description);
    return document.toPlainText().remove(QChar::ObjectReplacementCharacter).trimmed();
}

QStringList catalogTypes()
{
    using MapCatalog::Type;
    return {MapCatalog::typeLabel(Type::Standard), MapCatalog::typeLabel(Type::Roads),
            MapCatalog::typeLabel(Type::Contours), MapCatalog::typeLabel(Type::Wikipedia),
            MapCatalog::typeLabel(Type::Depth), MapCatalog::typeLabel(Type::Travel),
            MapCatalog::typeLabel(Type::StarMap), MapCatalog::typeLabel(Type::Font),
            MapCatalog::typeLabel(Type::Hillshade), MapCatalog::typeLabel(Type::Slope),
            MapCatalog::typeLabel(Type::Sqlite), MapCatalog::typeLabel(Type::DepthContour),
            MapCatalog::typeLabel(Type::GeoTiff), MapCatalog::typeLabel(Type::Gpx),
            MapCatalog::typeLabel(Type::Weather), MapCatalog::typeLabel(Type::Voice)};
}

QVariantMap itemDetails(const QString &archiveName, const QList<MapCatalog::Entry> &entries,
                        const QSet<QString> &updates,
                        const std::function<QString(const MapCatalog::Entry &)> &localPath)
{
    if (archiveName.isEmpty())
        return {};
    const auto [item, ambiguous] = MapCatalog::findEntry(entries, archiveName);
    if (!item || ambiguous)
        return {};
    const auto path = localPath(*item);
    return {{QStringLiteral("title"), item->title},
            {QStringLiteral("archiveName"), item->catalogId()},
            {QStringLiteral("fileName"), item->fileName},
            {QStringLiteral("type"), MapCatalog::typeLabel(item->type)},
            {QStringLiteral("description"), displayDescription(item->regionId, item->description)},
            {QStringLiteral("descriptionLinks"), item->descriptionLinks},
            {QStringLiteral("regionId"), item->regionId},
            {QStringLiteral("downloadActionLabel"), item->downloadActionLabel},
            {QStringLiteral("sourceName"), item->sourceName},
            {QStringLiteral("deprecated"), item->deprecated},
            {QStringLiteral("firstSubName"), item->firstSubName},
            {QStringLiteral("secondSubName"), item->secondSubName},
            {QStringLiteral("downloadSize"), item->downloadSize > 0 ? QLocale().formattedDataSize(item->downloadSize) : QString()},
            {QStringLiteral("installedSize"), item->installedSize > 0 ? QLocale().formattedDataSize(item->installedSize) : QString()},
            {QStringLiteral("timestamp"), item->timestamp > 0 ? QDateTime::fromMSecsSinceEpoch(item->timestamp) : QDateTime()},
            {QStringLiteral("installed"), QFileInfo::exists(path)},
            {QStringLiteral("updateAvailable"), updates.contains(item->fileName)},
            {QStringLiteral("localUrl"), QFileInfo::exists(path) ? QUrl::fromLocalFile(path) : QUrl()}};
}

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
