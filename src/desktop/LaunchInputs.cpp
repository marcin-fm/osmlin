#include "LaunchInputs.h"
#include "LaunchFile.h"
#include "backup/PlaceBackup.h"

#include <QCommandLineParser>
#include <QCoreApplication>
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

static bool isLoopbackFixture(const QUrl &url)
{
    return url.scheme() == u"http" && (url.host() == u"127.0.0.1" || url.host() == u"::1")
        && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment();
}

std::optional<DesktopLaunch> DesktopLaunch::parse(const QCoreApplication &app)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Offline maps for Linux"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("input"), QObject::tr("OBF maps, GPX tracks, Wikivoyage books, one OsmAnd backup or one map link"),
                                 QStringLiteral("[input…]"));
    const QCommandLineOption shortcutOption(QStringLiteral("shortcut"),
        QObject::tr("Open a launcher action."), QStringLiteral("action"));
    parser.addOption(shortcutOption);
    const QCommandLineOption liveUpdateOption(QStringLiteral("check-due-live-updates"),
        QObject::tr("Check due live updates once without opening a window."));
    parser.addOption(liveUpdateOption);
    const QCommandLineOption liveFixtureOption(QStringLiteral("live-update-local-fixture"),
        QObject::tr("Use a loopback HTTP fixture for the one-shot live update check."), QStringLiteral("url"));
    parser.addOption(liveFixtureOption);
    const QCommandLineOption downloadFixtureOption(QStringLiteral("download-local-fixture"),
        QObject::tr("Use a loopback HTTP fixture for offline map downloads."), QStringLiteral("url"));
    parser.addOption(downloadFixtureOption);
    parser.process(app);
    DesktopLaunch launch;
    launch.liveUpdateOnly = parser.isSet(liveUpdateOption);
    if (parser.isSet(downloadFixtureOption)) {
        launch.downloadFixture = QUrl(parser.value(downloadFixtureOption));
        if (launch.liveUpdateOnly || !isLoopbackFixture(launch.downloadFixture)) {
            qCritical("The download fixture must be a loopback HTTP URL used with the graphical app.");
            return std::nullopt;
        }
    }
    if (parser.isSet(liveFixtureOption)) {
        launch.liveFixture = QUrl(parser.value(liveFixtureOption));
        if (!launch.liveUpdateOnly || !isLoopbackFixture(launch.liveFixture)) {
            qCritical("The live-update fixture must be a loopback HTTP URL used with the one-shot check.");
            return std::nullopt;
        }
    }
    if (launch.liveUpdateOnly && (!parser.positionalArguments().isEmpty() || parser.isSet(shortcutOption))) {
        qCritical("The live-update check cannot be combined with files or launcher actions.");
        return std::nullopt;
    }
    launch.actions = parser.values(shortcutOption);
    if (!LaunchInputs::acceptsShortcut(launch.actions)) {
        qCritical().noquote() << QObject::tr("Specify one of these launcher actions: %1")
                                    .arg(LaunchInputs::shortcuts().join(QStringLiteral(", ")));
        return std::nullopt;
    }

    launch.hasArguments = !parser.positionalArguments().isEmpty();
    if (!launch.inputs.parse(parser.positionalArguments()))
        return std::nullopt;

    return launch;
}
