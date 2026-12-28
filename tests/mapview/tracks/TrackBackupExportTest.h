#pragma once

#include <QObject>

class TrackBackupExportTest : public QObject
{
    Q_OBJECT

private slots:
    void exportsStyledTrackWithoutChangingSource();
    void preservesSelectionDuringPickerReentry();
    void backsUpTrackWithOnlyBasicAppearanceOverrides();
    void backsUpTrackWithOtherEffectiveAppearanceOverride();
};
