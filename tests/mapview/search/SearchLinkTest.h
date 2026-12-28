#pragma once

#include <QObject>

class SearchLinkTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesSharedCoordinate_data();
    void parsesSharedCoordinate();
    void drainsExternalEntriesInOrder();
    void keepsBicycleLinkOverridesTemporary();
};
