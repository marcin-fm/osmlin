#pragma once

#include <QObject>

class SearchLinkTest : public QObject
{
    Q_OBJECT

private slots:
    void omitsCategoryAndDuplicateAddressFromShare();
    void parsesSharedCoordinate_data();
    void parsesSharedCoordinate();
    void drainsExternalEntriesInOrder();
    void discardsClosedOuterSearchOrigin();
    void keepsBicycleLinkOverridesTemporary();
};
