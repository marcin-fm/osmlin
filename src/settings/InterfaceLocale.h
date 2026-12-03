#pragma once

#include <QLocale>
#include <QString>

// An unknown persisted value must not change the system locale or direction.
inline QLocale interfaceLocale(const QString &preference, const QLocale &systemLocale)
{
    if (preference == QLatin1String("en") || preference == QLatin1String("fr")
        || preference == QLatin1String("de") || preference == QLatin1String("ar"))
        return QLocale(preference);
    return systemLocale;
}
