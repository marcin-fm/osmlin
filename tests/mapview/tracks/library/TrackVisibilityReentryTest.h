#pragma once

#include <QObject>

class TrackVisibilityReentryTest : public QObject
{
    Q_OBJECT
private slots:
    void nestedHide_data();
    void nestedHide();
    void nestedHideRestoreHide_data();
    void nestedHideRestoreHide();
    void relocationDuringRestore_data();
    void relocationDuringRestore();
    void removalDuringRestore_data();
    void removalDuringRestore();
    void senderDestroyedDuringRestore_data();
    void senderDestroyedDuringRestore();
    void emptyRestoreClearsErrorWithoutVisibilitySignals();
};
