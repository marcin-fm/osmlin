#pragma once

#include <QObject>

class ProfileArchiveGuiTest : public QObject
{
    Q_OBJECT

private slots:
    void skipsExistingProfileAndRestoresMissingPreferences();
    void importsAndroidProfiles();
    void roundTripsViewAngleVisibility();
    void preservesUnknownImportedProfileIconOnColorEdit();
    void preservesConflictingProfileCopiesAfterReopen();
    void restoresRetainedUnitsWithoutOverridingLocalChoices();
    void rejectsInvalidProfileArchives();
    void reportsValidProfileImportSettingsFailure();
    void retriesProfileImportAfterSettingsRecovery();
    void suggestsActiveProfileExportFilename();
    void opensProfileImportWithTouch();
    void resolvesMixedProfileImportChoice_data();
    void resolvesMixedProfileImportChoice();
    void managesCustomApplicationProfiles();
    void editsApplicationProfilesWithTouch();
};
