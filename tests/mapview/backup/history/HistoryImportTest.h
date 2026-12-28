#pragma once

#include <QObject>

class HistoryImportTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsForeignThreadChanges();
    void preservesAdjacentPoiIds();
    void rejectsMalformedNavigation();
    void rollsBackSearchOnNavigationFailure();
    void preservesIndependentWriter();
    void preservesReplacementProvider();
    void preservesNewerSearchEdit();
};
