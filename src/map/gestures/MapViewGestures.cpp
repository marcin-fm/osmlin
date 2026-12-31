#include "map/MapView.h"
#include "map/gestures/DoubleTapZoomPolicy.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <QtMath>
#include <QQuickWindow>
#include <QTouchEvent>
#include <QScreen>
#include <QSet>

namespace {
class TouchCancelObserver : public QObject
{
public:
    explicit TouchCancelObserver(MapView *map) : QObject(map), m_map(map)
    {
        connect(map, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) { watch(window); });
        watch(map->window());
    }

private:
    void watch(QQuickWindow *window)
    {
        ++m_touchGeneration;
        m_freshContacts.clear();
        m_requireFreshContacts = true;
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = window;
        if (window)
            window->installEventFilter(this);
    }
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_window && event->type() == QEvent::TouchCancel) {
            ++m_touchGeneration;
            m_freshContacts.clear();
            m_requireFreshContacts = true;
            emit m_map->windowTouchCanceled();
        }
        if (watched == m_window && (event->type() == QEvent::TouchBegin || event->type() == QEvent::TouchUpdate || event->type() == QEvent::TouchEnd)) {
            auto *touch = static_cast<QTouchEvent *>(event);
            if (m_requireFreshContacts) {
                for (const auto &point : touch->points()) {
                    if (point.state() == QEventPoint::State::Pressed)
                        m_freshContacts.insert(point.id());
                    else if (point.state() == QEventPoint::State::Released)
                        m_freshContacts.remove(point.id());
                }
            }
            if (event->type() == QEvent::TouchBegin || event->type() == QEvent::TouchEnd
                    || std::any_of(touch->points().cbegin(), touch->points().cend(),
                                   [](const QEventPoint &point) { return point.state() == QEventPoint::State::Pressed; }))
                ++m_touchGeneration;
            QList<QEventPoint> active;
            for (const auto &point : touch->points())
                if (point.state() != QEventPoint::State::Released)
                    active.append(point);
            emit m_map->windowTouchContactsChanged(active.size(), active.size() == 1 ? active.first().id() : -1);
            if (active.size() == 2 && (!m_requireFreshContacts
                    || (m_freshContacts.contains(active[0].id()) && m_freshContacts.contains(active[1].id())))) {
                const auto a = active[0];
                const auto b = active[1];
                const auto generation = m_touchGeneration;
                const auto first = m_map->mapFromScene(a.position());
                const auto second = m_map->mapFromScene(b.position());
                if (m_pairGeneration != generation) {
                    m_pairGeneration = generation;
                    m_firstId = a.id();
                    m_secondId = b.id();
                    m_firstStart = first;
                    m_secondStart = second;
                }
                if (a.id() != m_firstId || b.id() != m_secondId)
                    return false;
                const auto firstStart = m_firstStart;
                const auto secondStart = m_secondStart;
                emit m_map->windowTwoTouchSample(a.id(), b.id(), firstStart, secondStart, first, second);
            }
            if (active.size() == 1 && (!m_requireFreshContacts || m_freshContacts.contains(active[0].id()))) {
                const auto point = active.first();
                const auto position = m_map->mapFromScene(point.position());
                const auto generation = m_touchGeneration;
                QMetaObject::invokeMethod(this, [this, generation, id = point.id(), position] {
                    if (generation == m_touchGeneration)
                        emit m_map->windowSingleTouchSample(id, position);
                }, Qt::QueuedConnection);
            }
        }
        return false;
    }
    MapView *m_map;
    QPointer<QQuickWindow> m_window;
    quint64 m_touchGeneration = 0;
    quint64 m_pairGeneration = 0;
    QSet<int> m_freshContacts;
    bool m_requireFreshContacts = false;
    int m_firstId = -1;
    int m_secondId = -1;
    QPointF m_firstStart;
    QPointF m_secondStart;
};
}

void observeMapTouchCancel(MapView *map)
{
    new TouchCancelObserver(map);
}

QObject *MapView::overlayItemOwner(QQuickItem *item) const
{
    // A Controls popup owns its visual item, but Item.parent in QML is the overlay.
    return item ? item->parent() : nullptr;
}

void MapView::beginGesture(const QPointF &position, bool dragging)
{
    clearRuler();
    pauseAutoZoom();
    m_orientationState.gestureActive = true;
    m_orientationState.twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    if (dragging)
        m_navigationCamera->beginDrag();
    m_inputs.append(Input{Input::Begin, position});
    update();
}

void MapView::moveGesture(const QPointF &position, qreal zoomDelta, qreal rotation)
{
    m_navigationCamera->moveGesture();
    m_inputs.append(Input{Input::Move, position, zoomDelta, rotation});
    update();
}

void MapView::moveTwoFingerGesture(const QPointF &firstStart, const QPointF &secondStart,
                                  const QPointF &first, const QPointF &second,
                                  qreal scale, qreal rotation)
{
    const auto anchor = (firstStart + secondStart) / 2;
    const auto previousMode = m_orientationState.twoFingerMode;
    m_orientationState.twoFingerMode = TwoFingerGesturePolicy::classify(
        m_orientationState.twoFingerMode, firstStart, secondStart, first, second);
    if (previousMode == TwoFingerGesturePolicy::Mode::Pending
        && m_orientationState.twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt) {
        m_orientationState.gestureElevation = m_orientationState.elevation;
        m_inputs.append(Input{Input::Begin, anchor});
    }

    const auto secondDelta = second - secondStart;
    if (m_orientationState.twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt)
        elevateTo(m_orientationState.gestureElevation + secondDelta.y() / 8, anchor);
    else if (m_orientationState.twoFingerMode == TwoFingerGesturePolicy::Mode::Transform)
        moveGesture((first + second) / 2, std::clamp<qreal>(1.5 * std::log2(scale), -4, 4), rotation);
}

void MapView::endGesture()
{
    m_navigationCamera->endGesture();
    m_orientationState.gestureActive = false;
    if (m_orientationState.twoFingerMode == TwoFingerGesturePolicy::Mode::Tilt) {
        m_orientationState.preferredTilt = m_orientationState.elevation;
        emit tiltPreferenceChanged();
    }
    m_orientationState.twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    m_inputs.append(Input{Input::End, {}});
    update();
}

void MapView::elevateTo(float elevation, const std::optional<QPointF> &anchor)
{
    const float angle = std::clamp(elevation, 10.0f, 90.0f);
    if (angle == m_orientationState.elevation)
        return;
    m_orientationState.elevation = angle;
    Input input{anchor ? Input::Tilt : Input::Elevate, anchor.value_or(QPointF())};
    input.elevation = angle;
    m_inputs.append(input);
    update();
    emit elevationChanged();
}

void MapView::restoreTilt(float elevation, float preferredTilt)
{
    if (m_orientationState.gestureActive)
        m_orientationState.twoFingerMode = TwoFingerGesturePolicy::Mode::Transform;
    m_orientationState.preferredTilt = std::isfinite(preferredTilt) ? std::clamp(preferredTilt, 10.0f, 90.0f) : 90;
    elevateTo(std::isfinite(elevation) ? elevation : 90);
}

void MapView::toggleTilt()
{
    if (!m_mapAvailable)
        return;
    const float defaultAngle = 90 - (std::clamp(qRound(m_zoom), 3, 17) - 2) * 5;
    const float tiltAngle = m_orientationState.preferredTilt == 90 ? defaultAngle : m_orientationState.preferredTilt;
    elevateTo(m_orientationState.elevation == 90 ? tiltAngle : 90);
    emit tiltPreferenceChanged();
}

void MapView::zoomAt(const QPointF &position, qreal delta)
{
    clearRuler();
    pauseAutoZoom();
    m_inputs.append(Input{Input::Zoom, position, delta});
    update();
}

qreal MapView::doubleTapPhysicalScale() const
{
    return window() ? window()->devicePixelRatio() : 1;
}

qreal MapView::doubleTapPhysicalDpi() const
{
    if (!window() || !window()->screen())
        return 160;
    const auto *screen = window()->screen();
    return DoubleTapZoomPolicy::logicalPhysicalDpi(screen->logicalDotsPerInchX(),
                                                   screen->devicePixelRatio());
}

qreal MapView::doubleTapDragDelta(const QPointF &first, const QPointF &current) const
{
    const auto scale = doubleTapPhysicalScale();
    return DoubleTapZoomPolicy::dragZoom(first * scale, current * scale,
                                         doubleTapPhysicalDpi(), int(height() * scale));
}

void MapView::moveDoubleTapZoom(const QPointF &anchor, qreal delta)
{
    m_inputs.append(Input{Input::DoubleTapZoom, anchor, delta});
    update();
}
