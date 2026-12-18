#pragma once

#include <QHash>
#include <QSettings>
#include <QString>

namespace RouteSettings {
template<typename Value, typename IsValid>
inline void readProfileIntegers(QSettings &settings, const QString &group, QHash<QString, Value> &values,
                                IsValid isValid)
{
    values.clear();
    settings.beginGroup(group);
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int value = settings.value(profile).toInt(&valid);
        if (valid && isValid(value))
            values.insert(profile, static_cast<Value>(value));
    }
    settings.endGroup();
}

inline void readProfileFlags(QSettings &settings, const QString &group, QHash<QString, bool> &flags)
{
    flags.clear();
    settings.beginGroup(group);
    for (const auto &profile : settings.childKeys())
        flags.insert(profile, settings.value(profile).toBool());
    settings.endGroup();
}
}
