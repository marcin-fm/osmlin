#pragma once

#include <QObject>

class TrackFilterReentryTest : public QObject
{
    Q_OBJECT
private slots:
    void replacesSlopeSourceDuringCalculation();
    void reloadsSlopeSourceBeforeDelivery();
    void destroysLibraryDuringSlopeCalculation();
    void filtersRouteOnlyDisplay();
    void rejectsReplacementAfterParsing();
    void filtersBelowLinkedStorageRoot();
    void keepsMetadataAfterEmptySegments();
    void retainsOriginalRouteEdges();
    void dropsMetadataOnDiscontinuousJoin();
    void dropsMetadataAcrossFilteredGap();
    void keepsPublishedCopyAfterSettingsFailure();
    void filterSaveFailureReentrantDeletion();
    void filterSaveFailureRestoresBeforeErrorWithoutPublishing();
    void filterSaveSuccessReentrantRelocation();
    void filterSaveFailureReentrantUpdate();
    void filterSaveSuccessReentrantUpdate();
    void filterSaveSuccessReentrantDestruction();
    void nestedTrackDisplayPublicationRetainsGuard();
    void filteredDisplayPublicationAllowsOwnerDestruction();
    void nestedFilterCommitDuringDisplayRefresh();
    void publicationGuardRestoredAfterException();
    void nestedPublicationDoesNotSuppressAppearanceRefresh();
};
