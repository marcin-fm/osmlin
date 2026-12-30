#pragma once

#include <QObject>

class SmartTrackFolderTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void organizesSmartFolderTracks();
    void groupsTracksByMeasuredValues_data();
    void groupsTracksByMeasuredValues();
    void sortsSmartFolderGroups();
    void opensNearestCityGroupWithTouch();
    void positionsCompactSmartFolderSortSheet();
    void boundsLongTrackFolderHeading();
    void localizedTrackResultCounts_data();
    void localizedTrackResultCounts();
    void organizesSmartFolderWithTouch();
    void combinesListAlternativesWithRequiredTrackAttributes();
    void filtersTracksAndPersistsSmartFolders();
    void managesSmartTrackFoldersWithTouch();
};
