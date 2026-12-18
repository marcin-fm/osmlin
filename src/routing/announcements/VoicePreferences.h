#pragma once

#include <QHash>
#include <QString>

class QSettings;

namespace VoicePreferences {
void loadSpokenWarnings(QSettings &settings, QHash<QString, int> &spokenWarnings);
}
