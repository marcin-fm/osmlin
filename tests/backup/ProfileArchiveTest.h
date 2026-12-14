#pragma once

#include <QObject>

class ProfileArchiveTest : public QObject
{
    Q_OBJECT
private slots:
    void roundTripsProfileAndRejectsMissingArchive();
    void inlinePreferencesOverrideBody();
    void rejectsMalformedOwner_data();
    void rejectsMalformedOwner();
    void filtersOwnersAndRejectsMalformedMixedArchive_data();
    void filtersOwnersAndRejectsMalformedMixedArchive();
    void rejectsShortArchiveEntries();
    void rejectsArchiveFileSizeChanges();
};
