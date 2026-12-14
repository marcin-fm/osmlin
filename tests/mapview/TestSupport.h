#pragma once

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

class TestPositionSource : public QGeoPositionInfoSource
{
public:
    TestPositionSource() : QGeoPositionInfoSource(nullptr),
        epoch(QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() - 600, QTimeZone::UTC)) {}

    QGeoPositionInfo lastKnownPosition(bool) const override { return cached; }
    PositioningMethods supportedPositioningMethods() const override { return AllPositioningMethods; }
    int minimumUpdateInterval() const override { return 100; }
    Error error() const override { return NoError; }
    void startUpdates() override { methodsAtStart = preferredPositioningMethods(); ++starts; if (synchronous.isValid()) emit positionUpdated(synchronous); }
    void stopUpdates() override { ++stops; }
    void requestUpdate(int) override {}

    void report(const QPointF &point, int seconds, double accuracy = 20, double bearing = -1,
                double speed = 2.5, double altitude = 35);

    int starts = 0;
    PositioningMethods methodsAtStart = NoPositioningMethods;
    int stops = 0;
    QDateTime epoch;
    QGeoPositionInfo cached;
    QGeoPositionInfo synchronous;
};

QImage mapImage(QQuickWindow *window);
bool hasMapDetail(const QImage &image);
QImage changedMapImage(QQuickWindow *window, std::initializer_list<QImage> excluded);
bool showsRoute(const QImage &image);
bool showsTrack(const QImage &image, QRgb color);
void saveScreenshot(QQuickWindow *window, const QString &name);
QUrl testMap();
QQuickItem *sceneItem(QQuickItem *item, const QString &name);
QQuickItem *visibleItemWithText(QQuickWindow *window, const QString &text);
QQuickItem *visibleItemWithTextInVisibleWindows(const QString &text);
enum class PickerWindows { All, Visible };
QQuickItem *fileNameTextField(PickerWindows scope);
QPoint sceneCenter(const QQuickItem *item);
void revealControl(QQuickItem *item);
void tapDrawerAction(QQuickWindow *window, QObject *drawer, QObject *action,
                     QPointingDevice *touch, const QString &screenshot);
void openPlaceActions(QQuickWindow *window, QPointingDevice *touch);
void tapPlaceAction(QQuickWindow *window, QPointingDevice *touch, const char *name);
void waitForLayers(QQuickWindow *window);
void continueToRouteOptions(QQuickWindow *window, QPointingDevice *touch,
                            const QString &sheetAction = QStringLiteral("routeSheetNavigationSettings"));

} // namespace MapViewTestSupport
