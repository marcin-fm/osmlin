#include "LaunchInputs.h"
#include "LaunchFile.h"
#include "backup/PlaceBackup.h"

#include <QDebug>
#include <QFileInfo>
#include <QObject>

QStringList LaunchInputs::shortcuts()
{
    return {QStringLiteral("navigate_to_home"), QStringLiteral("navigate_to_work"),
            QStringLiteral("start_recording"), QStringLiteral("search"),
            QStringLiteral("my_places"), QStringLiteral("navigate_to")};
}

bool LaunchInputs::acceptsShortcut(const QStringList &actions)
{
    return actions.isEmpty() || (actions.size() == 1 && shortcuts().contains(actions.first()));
}

bool LaunchInputs::parse(const QStringList &arguments)
{
    *this = LaunchInputs{};
    for (const auto &argument : arguments) {
        if (argument.startsWith(QLatin1String("geo:"), Qt::CaseInsensitive)) {
            if (link || !navigationUrl.isEmpty() || !(link = GeoLink::parse(argument))) {
                qCritical().noquote() << QObject::tr("Specify only one map link, with a valid destination.");
                return false;
            }
            activationArguments.append(argument);
            continue;
        }
        const QUrl url(argument);
        if (NavigationLink::matches(url)) {
            if (link || !navigationUrl.isEmpty() || !NavigationLink::parse(url)) {
                qCritical().noquote() << QObject::tr("Specify only one map link, with a valid destination.");
                return false;
            }
            navigationUrl = url;
            activationArguments.append(argument);
            continue;
        }
        const auto localUrl = launchLocalFile(argument);
        if (localUrl.isEmpty()) {
            qCritical().noquote() << QObject::tr("Unsupported URL: %1").arg(argument);
            return false;
        }
        // Resolve relative filenames in the launching process before forwarding.
        activationArguments.append(localUrl.toString());
        const QFileInfo file(localUrl.toLocalFile());
        const auto suffix = file.suffix().toLower();
        if (suffix == u"gpx" || suffix == u"kml" || suffix == u"kmz")
            trackFiles.append(localUrl);
        else if (file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
            travelBooks.append(localUrl);
        else if (PlaceBackup::isImportFileName(file.fileName())) {
            if (!backupFile.isEmpty()) {
                qCritical().noquote() << QObject::tr("Open one OsmAnd backup at a time.");
                return false;
            }
            backupFile = localUrl;
        }
        else if (file.suffix().compare(QLatin1String("obf"), Qt::CaseInsensitive) == 0)
            maps.append(localUrl);
        else {
            qCritical().noquote() << QObject::tr("Unsupported file type: %1").arg(argument);
            return false;
        }
    }
    return true;
}
