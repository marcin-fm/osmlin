#pragma once

#include <QObject>

class HelpTest : public QObject
{
    Q_OBJECT

private slots:
    void browsesHelpWithTouch();
    void opensDirectionsOverRenderedMap();
    void dismissesDrawerOverSearchWithTouch();
    void updatesDesktopDrawerIconWithPalette();
    void drawerInterceptsMapTouch();
    void drawerDismissalDoesNotTapMap_data();
    void drawerDismissalDoesNotTapMap();
};
