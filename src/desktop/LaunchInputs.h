#pragma once

#include "GeoLink.h"

#include <QStringList>
#include <QUrl>
#include <QVariantList>

struct LaunchInputs
{
    static QStringList shortcuts();
    static bool acceptsShortcut(const QStringList &actions);
    bool parse(const QStringList &arguments);

    QVariantList maps;
    QList<QUrl> trackFiles;
    QList<QUrl> travelBooks;
    QUrl backupFile;
    std::optional<GeoLink> link;
    QUrl navigationUrl;
    QStringList activationArguments;
};

class QCoreApplication;

// Cold startup only. Warm activation replaces the inputs and actions, never the mode.
struct DesktopLaunch
{
    static std::optional<DesktopLaunch> parse(const QCoreApplication &app);

    LaunchInputs inputs;
    QStringList actions;
    bool liveUpdateOnly = false;
    QUrl downloadFixture;
    QUrl liveFixture;
    bool hasArguments = false;
};
