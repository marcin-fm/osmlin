#pragma once

#include <QObject>

class NavigationAddressTest : public QObject
{
    Q_OBJECT

private slots:
    void ignoresOldAddressAfterTargetReplacement();
    void recordsAppliedDraftAddress();
    void restoresUnnamedNavigationTarget();
    void rejectsBlockedNavigationWrites();
};
