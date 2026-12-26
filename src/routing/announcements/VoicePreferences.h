#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariant>

class QSettings;

// Owns per-profile voice choices and their on-disk compatibility rules.
class VoicePreferences
{
public:
    enum Flag { Muted, StreetNames, ExitNumbers, Directions, GpsStatus };
    void load(QSettings &settings);
    bool flag(Flag flag, const QString &profile, const QString &follow) const;
    bool setFlag(Flag flag, const QString &profile, const QString &follow, bool value, QSettings *settings);
    QString provider(const QString &profile, const QString &follow) const;
    bool setAvailableEngines(const QStringList &engines);
    QVariantList providers(const QString &profile, const QString &follow) const;
    bool acceptsProvider(const QString &value, const QString &profile, const QString &follow) const;
    void setProvider(const QString &follow, const QString &value, QSettings *settings);
    int keepInforming(const QString &profile, const QString &follow) const;
    bool setKeepInforming(const QString &profile, const QString &follow, int minutes, QSettings *settings);
    int spokenWarnings(const QString &profile, const QString &follow, QSettings *settings) const;
    bool setSpokenWarning(const QString &profile, const QString &follow, int warning, bool enabled, QSettings *settings);

private:
    QHash<QString, bool> &flags(Flag flag);
    const QHash<QString, bool> &flags(Flag flag) const;
    QHash<QString, bool> m_muted, m_streetNames, m_exitNumbers, m_directions, m_gpsStatus;
    QHash<QString, QString> m_providers;
    QStringList m_engines;
    QHash<QString, int> m_keepInforming, m_warnings;
};
