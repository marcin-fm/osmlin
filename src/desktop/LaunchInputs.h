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
