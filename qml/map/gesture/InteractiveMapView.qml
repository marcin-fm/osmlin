import QtQuick
import QtQuick.Controls as QQC
import Osmlin

MapView {
    id: map

    required property var placeActionsPanel
    required property var keyboardProfiles
    required property var navigationInfo
    required property bool measuring
    required property bool drawerOpened
    required property bool editPointsOpen

    signal keyboardActionRequested(string action)

    // Passive grabs can reach the map under a popup. Menus are modeless but
    // their scroll and dismissal gestures should not move or select the map.
    readonly property bool blockingPopupVisible: {
        for (const item of QQC.Overlay.overlay?.visibleChildren ?? []) {
            const popup = map.overlayItemOwner(item)
            // Menu exposes menuAt as well as itemAt and contentModel. Avoid
            // instanceof on an owner returned as QObject*.
            const menu = popup?.contentModel !== undefined && typeof popup?.itemAt === "function"
                         && typeof popup?.menuAt === "function"
            if (popup?.visible && (popup.modal === true || menu))
                return true
        }
        return false
    }
    readonly property bool gesturesBlocked: gestures.popupBlockingInput || gestures.placeGestureBlocked || popupTouch.blocked
    readonly property bool pickingRoutePoint: routePlanner.state === RoutePlanner.PickStart
                                               || routePlanner.state === RoutePlanner.PickDestination
    property alias touchStarted: gestures.touchStarted
    property alias hadTwoTouches: gestures.hadTwoTouches
    property alias twoFingerTapCanceled: gestures.twoFingerTapCanceled
    property alias placeGestureBlocked: gestures.placeGestureBlocked
    property alias mapGestureBegun: gestures.mapGestureBegun
    property alias rulerFirst: gestures.rulerFirst
    property alias rulerSecond: gestures.rulerSecond
    property point pendingTapPosition
    property point firstTapPressPosition
    property bool pendingTapTouch: false
    property int pendingTapDevice: -1
    property bool pendingTapValid: false
    property bool secondTapEligible: false
    property int pendingTapGeneration: 0
    property int secondTouchGeneration: 0
    property point secondTapPressPosition

    function cancelPendingMapTap() {
        ++pendingTapGeneration
        singleTapTimer.stop()
        pendingTapValid = false
    }

    function finishSecondTouch() {
        if (!secondTapEligible)
            return
        secondTapEligible = false
        const generation = pendingTapGeneration
        const contact = secondTouchGeneration
        Qt.callLater(() => {
            if (map.secondTouchGeneration !== contact || map.pendingTapGeneration !== generation)
                return
            if (map.pendingTapValid)
                map.cancelPendingMapTap()
        })
    }

    Timer {
        id: singleTapTimer
        interval: Qt.styleHints.mouseDoubleClickInterval
        onTriggered: map.deliverPendingMapTap()
    }

    function deliverPendingMapTap() {
        if (!pendingTapValid)
            return
        singleTapTimer.stop()
        pendingTapValid = false
        if (!map.mapAvailable || map.gesturesBlocked || map.measuring || map.pickingRoutePoint || map.navigationInfo?.enabled)
            return
        map.forceActiveFocus()
        map.selectPoi(map.pendingTapPosition)
        if (map.distanceByTap && (!map.hadTwoTouches || !map.pendingTapTouch))
            map.measureTap(map.pendingTapPosition)
    }

    Connections {
        target: gestures
        function onPopupBlockingInputChanged() {
            if (gestures.popupBlockingInput)
            {
                map.cancelPendingMapTap()
                map.secondTapEligible = false
            }
        }
    }

    Accessible.role: map.navigationInfo?.enabled ? Accessible.Button : Accessible.Pane
    Accessible.name: qsTranslate("Main", "Map")
    Accessible.description: map.navigationInfo?.enabled
                            ? qsTranslate("Main", "Activate to announce navigation information.") : ""
    onMapPointSelected: location => map.placeActionsPanel.show(location, "", "", false)
    onMapMarkerSelected: (location, name) => map.placeActionsPanel.selectSavedPlace(location, name, "", false)
    onAisTargetSelected: (location, details) => map.placeActionsPanel.selectAisTarget(location, details)
    onTrackWaypointSelected: (fileName, waypoint) =>
        map.placeActionsPanel.selectTrackWaypoint(fileName, waypoint)
    onPoiSelected: (location, name, category, wikipedia, osmPoi) =>
        map.placeActionsPanel.selectPoi(location, name, category, wikipedia, osmPoi)
    onOpenedMapsChanged: map.placeActionsPanel.dismiss()
    Accessible.onPressAction: {
        if (map.navigationInfo?.enabled)
            map.navigationInfo.requestNavigationHint()
    }

    Keys.onPressed: event => {
        if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier
                && event.modifiers !== Qt.ShiftModifier)
            return
        if (map.navigationInfo?.enabled
                && (event.key === Qt.Key_Space || event.key === Qt.Key_Return
                    || event.key === Qt.Key_Enter)) {
            map.navigationInfo.requestNavigationHint()
            event.accepted = true
            return
        }
        const keys = { [Qt.Key_Up]: "Up", [Qt.Key_Down]: "Down",
                       [Qt.Key_Left]: "Left", [Qt.Key_Right]: "Right",
                       [Qt.Key_Plus]: "Plus", [Qt.Key_Equal]: "Equals",
                       [Qt.Key_Minus]: "Minus", [Qt.Key_C]: "C", [Qt.Key_D]: "D",
                       [Qt.Key_N]: "N", [Qt.Key_S]: "S" }
        const action = map.keyboardProfiles?.keyboardActions[keys[event.key]] ?? ""
        if (action) {
            map.keyboardActionRequested(action)
            event.accepted = true
        }
    }

    MapGestureCoordinator {
        id: gestures
        objectName: "testMapGestureCoordinator"
        mapView: map
        dragHandler: drag
        pinchHandler: pinch
        firstTouchHandler: firstTouch
        secondTouchHandler: secondTouch
        placeActionsPanel: map.placeActionsPanel
        measuring: map.measuring
    }

    PopupTouchGuard {
        id: popupTouch
        popupVisible: gestures.popupBlockingInput
    }

    Connections {
        target: map
        function onWindowTouchCanceled() { gestures.twoFingerTapCanceled = true }
    }

    DragHandler {
        id: drag
        objectName: "testMapDragHandler"
        enabled: !map.drawerOpened && !map.editPointsOpen && !map.gesturesBlocked

        target: null
        onActiveChanged: {
            if (active)
                map.cancelPendingMapTap()
            gestures.dragActiveChanged()
        }
        onActiveTranslationChanged: gestures.dragMoved()
    }

    PointHandler {
        id: firstTouch
        objectName: "testMapFirstTouchHandler"
        acceptedDevices: PointerDevice.TouchScreen
        target: null
        onActiveChanged: {
            if (active)
                ++map.secondTouchGeneration
            if (active && !secondTouch.active && singleTapTimer.running && map.pendingTapTouch) {
                map.secondTapPressPosition = point.pressPosition
                map.secondTapEligible = Math.hypot(point.pressPosition.x - map.firstTapPressPosition.x,
                                                   point.pressPosition.y - map.firstTapPressPosition.y)
                                        <= Qt.styleHints.touchDoubleTapDistance
                if (map.secondTapEligible)
                    singleTapTimer.stop()
            } else if (!active && !secondTouch.active)
                map.finishSecondTouch()
            if (active && secondTouch.active) {
                map.cancelPendingMapTap()
                map.secondTapEligible = false
            }
            gestures.touchActivityChanged()
        }
        onCanceled: {
            map.twoFingerTapCanceled = true
            if (map.pendingTapValid && map.pendingTapTouch)
                map.cancelPendingMapTap()
            map.secondTapEligible = false
        }
        onPointChanged: {
            if (map.secondTapEligible && active
                    && Math.hypot(point.position.x - map.secondTapPressPosition.x,
                                  point.position.y - map.secondTapPressPosition.y) > Qt.styleHints.startDragDistance)
                map.cancelPendingMapTap()
            gestures.updateTapGesture()
            gestures.updateTouchGesture()
        }
    }

    PointHandler {
        id: secondTouch
        objectName: "testMapSecondTouchHandler"
        acceptedDevices: PointerDevice.TouchScreen
        target: null
        onActiveChanged: {
            if (active)
                ++map.secondTouchGeneration
            if (active && !firstTouch.active && singleTapTimer.running && map.pendingTapTouch) {
                map.secondTapPressPosition = point.pressPosition
                map.secondTapEligible = Math.hypot(point.pressPosition.x - map.firstTapPressPosition.x,
                                                   point.pressPosition.y - map.firstTapPressPosition.y)
                                        <= Qt.styleHints.touchDoubleTapDistance
                if (map.secondTapEligible)
                    singleTapTimer.stop()
            } else if (!active && !firstTouch.active)
                map.finishSecondTouch()
            if (active && firstTouch.active)
            {
                map.cancelPendingMapTap()
                map.secondTapEligible = false
            }
            gestures.touchActivityChanged()
        }
        onCanceled: {
            map.twoFingerTapCanceled = true
            if (map.pendingTapValid && map.pendingTapTouch)
                map.cancelPendingMapTap()
            map.secondTapEligible = false
        }
        onPointChanged: {
            if (map.secondTapEligible && active
                    && Math.hypot(point.position.x - map.secondTapPressPosition.x,
                                  point.position.y - map.secondTapPressPosition.y) > Qt.styleHints.startDragDistance)
                map.cancelPendingMapTap()
            gestures.updateTapGesture()
            gestures.updateTouchGesture()
        }
    }

    PinchHandler {
        id: pinch
        objectName: "testMapPinchHandler"
        enabled: !map.gesturesBlocked

        target: null
        onActiveChanged: gestures.pinchActiveChanged()
        onUpdated: gestures.pinchUpdated()
    }

    TapHandler {
        enabled: !map.gesturesBlocked && !map.measuring && (map.routePlanner.state === RoutePlanner.PickStart
                 || map.routePlanner.state === RoutePlanner.PickDestination)
        onTapped: eventPoint => map.chooseRoutePoint(eventPoint.position)
    }

    TapHandler {
        enabled: !map.gesturesBlocked && map.measuring && map.mapAvailable
        onTapped: eventPoint => map.pickMeasurementPoint(eventPoint.position)
    }

    TapHandler {
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable && !map.pickingRoutePoint
                 && !!map.navigationInfo?.enabled
        onLongPressed: {
            const selectCenter = map.location?.following
            map.selectMapPoint(selectCenter ? Qt.point(map.width / 2, map.height / 2) : point.position)
        }
        onTapped: {
            map.forceActiveFocus()
            map.navigationInfo.requestNavigationHint()
        }
    }

    TapHandler {
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable
                 && !map.pickingRoutePoint && !map.navigationInfo?.enabled
        onLongPressed: {
            map.cancelPendingMapTap()
            map.selectMapPoint(point.position)
        }
        onTapped: eventPoint => {
            if (eventPoint.device.type === PointerDevice.TouchScreen && map.hadTwoTouches)
                return
            const device = eventPoint.device.type
            const distance = device === PointerDevice.TouchScreen
                             ? Qt.styleHints.touchDoubleTapDistance
                             : Qt.styleHints.mouseDoubleClickDistance
            if (map.pendingTapValid && device === map.pendingTapDevice
                    && Math.hypot(eventPoint.position.x - map.pendingTapPosition.x,
                                  eventPoint.position.y - map.pendingTapPosition.y) <= distance) {
                map.cancelPendingMapTap()
                map.zoomAt(eventPoint.position, 1)
                return
            }
            map.deliverPendingMapTap()
            if (!map.mapAvailable || map.gesturesBlocked || map.measuring || map.pickingRoutePoint
                    || map.navigationInfo?.enabled)
                return
            map.pendingTapPosition = eventPoint.position
            map.firstTapPressPosition = eventPoint.pressPosition
            map.pendingTapDevice = device
            map.pendingTapTouch = device === PointerDevice.TouchScreen
            map.pendingTapValid = true
            ++map.pendingTapGeneration
            singleTapTimer.restart()
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable
                 && map.routePlanner.state !== RoutePlanner.PickStart
                 && map.routePlanner.state !== RoutePlanner.PickDestination
        onTapped: eventPoint => {
            map.cancelPendingMapTap()
            map.secondTapEligible = false
            map.selectMapPoint(eventPoint.position)
        }
    }

    WheelHandler {
        target: null
        enabled: !map.gesturesBlocked
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            const delta = event.angleDelta.y / 120
            if (delta !== 0)
                map.zoomAt(point.position, delta)
        }
    }
}
