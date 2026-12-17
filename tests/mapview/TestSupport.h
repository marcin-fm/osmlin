#pragma once

#include "location/TestPositionSource.h"

#include <QByteArray>
#include <QGeoPositionInfoSource>
#include <QImage>
#include <initializer_list>
#include <QPoint>
#include <QQuickItem>
#include <QTimeZone>
#include <QUrl>

class QPointingDevice;
class QQuickWindow;

namespace MapViewTestSupport {

extern const QByteArray waypointGroupGpx;

QImage mapImage(QQuickWindow *window);
bool hasMapDetail(const QImage &image);
QImage changedMapImage(QQuickWindow *window, std::initializer_list<QImage> excluded);
bool showsRoute(const QImage &image);
bool showsTrack(const QImage &image, QRgb color);
void saveScreenshot(QQuickWindow *window, const QString &name);
QUrl testMap();
QQuickItem *sceneItem(QQuickItem *item, const QString &name);
QQuickItem *visibleComboBoxPopupChoice(QQuickItem *combo, int index);
QQuickItem *visibleItemWithText(QQuickWindow *window, const QString &text);
QQuickItem *visibleItemWithTextInVisibleWindows(const QString &text);
enum class PickerWindows { All, Visible };
QQuickItem *fileNameTextField(PickerWindows scope);
QPoint sceneCenter(const QQuickItem *item);
void revealControl(QQuickItem *item);
QQuickItem *drawerActionItem(QQuickItem *parent, QObject *action);
void tapDrawerAction(QQuickWindow *window, QObject *drawer, QObject *action,
                     QPointingDevice *touch, const QString &screenshot);
void openPlaceActions(QQuickWindow *window, QPointingDevice *touch);
void tapPlaceAction(QQuickWindow *window, QPointingDevice *touch, const char *name);
void waitForLayers(QQuickWindow *window);
bool layersReady(QQuickWindow *window);
void continueToRouteOptions(QQuickWindow *window, QPointingDevice *touch,
                            const QString &sheetAction = QStringLiteral("routeSheetNavigationSettings"));

} // namespace MapViewTestSupport
