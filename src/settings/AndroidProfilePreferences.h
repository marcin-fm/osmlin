#pragma once

#include <QJsonObject>

class QSettings;

namespace AndroidProfilePreferences {
bool validSpeechRate(double rate);
void restore(QSettings &settings, const QString &id, const QJsonObject &prefs, bool onlyMissing = false);
QJsonObject exportPreferences(const QSettings &settings, const QString &id);
}
