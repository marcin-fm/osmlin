#pragma once

#include <QHash>
#include <QSettings>
#include <QString>

namespace RouteSettings {
inline void readProfileFlags(QSettings &settings, const QString &group, QHash<QString, bool> &flags)
{
    flags.clear();
    settings.beginGroup(group);
    for (const auto &profile : settings.childKeys())
        flags.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
}
}
