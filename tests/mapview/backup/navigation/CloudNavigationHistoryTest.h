#pragma once

#include <QObject>

class CloudNavigationHistoryTest : public QObject
{
    Q_OBJECT

private slots:
    void mergesCloudNavigationHistoryConflict();
    void syncsCloudNavigationHistoryAfterRestart();
    void cloudNavigationSyncProcessRestart();
    void togglesCloudNavigationCategoryWithTouch();
    void cloudNavigationHistory();
};
