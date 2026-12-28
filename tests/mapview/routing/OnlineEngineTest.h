#pragma once

#include <QObject>

class OnlineEngineTest : public QObject
{
    Q_OBJECT

private slots:
    void providerChangeDuringNotification();
    void nestedApiKeyNotification();
    void deletionDuringInstanceRename();
    void removeSharedEngineAcrossProfiles();
    void parsesDownloadedGpx();
    void matchesFallbackTraceWithAndWithoutRoads();
    void reportsOfflineFallbackFailure();
};
