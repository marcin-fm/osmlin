#pragma once

#include <QObject>

class SearchLinkTest : public QObject
{
    Q_OBJECT

private slots:
    void drainsExternalEntriesInOrder();
};
