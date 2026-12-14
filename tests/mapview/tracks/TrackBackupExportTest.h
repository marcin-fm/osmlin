#pragma once

#include <QObject>

class TrackBackupExportTest : public QObject
{
    Q_OBJECT

private slots:
    void backsUpTrackWithOnlyBasicAppearanceOverrides();
    void backsUpTrackWithOtherEffectiveAppearanceOverride();
};
