import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Window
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
    property point secondTapLastPosition
    property double secondTapDownTime: 0
    property bool doubleTapDragging: false
    property double firstTapUpTime: 0

    // Qt exposes logical-pixel style hints, not Android ViewConfiguration. Map
    // them to physical pixels before applying OsmAnd's integer comparisons.
    function physicalDistanceSquared(a, b) {
        const scale = map.doubleTapPhysicalScale()
        const dx = Math.trunc(a.x * scale) - Math.trunc(b.x * scale)
        const dy = Math.trunc(a.y * scale) - Math.trunc(b.y * scale)
        return dx * dx + dy * dy
    }

    function doubleTapSlop() {
        return Math.trunc(Qt.styleHints.touchDoubleTapDistance * map.doubleTapPhysicalScale() / 2)
    }

    function beginSecondTouch(position) {
        if (!singleTapTimer.running || !pendingTapTouch)
            return
        const slop = doubleTapSlop()
        if (Date.now() - firstTapUpTime > 300
                || physicalDistanceSquared(firstTapPressPosition, position) >= slop * slop)
            return
        secondTapPressPosition = position
        secondTapLastPosition = position
        secondTapDownTime = Date.now()
        secondTapEligible = true
        doubleTapDragging = false
        singleTapTimer.stop()
    }

    function moveSecondTouch(position) {
        if (!secondTapEligible)
            return
        secondTapLastPosition = position
        const slop = doubleTapSlop()
        if (!doubleTapDragging && physicalDistanceSquared(secondTapPressPosition, position) > slop * slop) {
            doubleTapDragging = true
            cancelPendingMapTap()
            map.beginGesture(Qt.point(map.width / 2, map.height / 2), false)
        }
        if (doubleTapDragging)
            map.moveDoubleTapZoom(Qt.point(map.width / 2, map.height / 2),
                                  map.doubleTapDragDelta(firstTapPressPosition, position))
    }

    function cancelSecondTouch() {
        if (doubleTapDragging)
            map.endGesture()
        doubleTapDragging = false
        secondTapEligible = false
    }

    function cancelInterruptedGesture() {
        gestures.cancelHandoff()
        map.cancelPendingMapTap()
        map.cancelSecondTouch()
    }

    function cancelPendingMapTap() {
        ++pendingTapGeneration
        singleTapTimer.stop()
        pendingTapValid = false
    }

    function finishSecondTouch() {
        if (!secondTapEligible)
            return
        if (doubleTapDragging) {
            cancelSecondTouch()
            return
        }
        const generation = pendingTapGeneration
        const contact = secondTouchGeneration
        Qt.callLater(() => {
            if (map.secondTouchGeneration !== contact || map.pendingTapGeneration !== generation)
                return
            if (map.pendingTapValid)
                map.cancelPendingMapTap()
            map.cancelSecondTouch()
        })
    }

    Timer {
        id: singleTapTimer
        interval: map.pendingTapTouch ? 300 : Qt.styleHints.mouseDoubleClickInterval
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
                map.cancelSecondTouch()
            }
        }
    }

    Accessible.role: map.navigationInfo?.enabled ? Accessible.Button : Accessible.Pane
    Accessible.name: qsTranslate("Main", "Map")
    Accessible.description: map.navigationInfo?.enabled
                            ? qsTranslate("Main", "Activate to announce navigation information.") : ""
    onMapPointSelected: location => map.placeActionsPanel.show(location, "", "", false)
    onMapMarkerSelected: (location, name, id) => map.placeActionsPanel.selectMarker(location, name, id)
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
        function onWindowTouchCanceled() {
            gestures.cancelHandoff()
            map.cancelPendingMapTap()
            map.cancelSecondTouch()
        }
        function onWindowTouchContactsChanged(count, singleId) { gestures.rawContactsChanged(count, singleId) }
        function onWindowSingleTouchSample(id, position) { gestures.rawHandoffSample(id, position) }
        function onWindowTwoTouchSample(a, b, firstStart, secondStart, first, second) {
            gestures.cacheRawPair(a, b, firstStart, secondStart, first, second)
        }
        function onEnabledChanged() { if (!map.enabled) map.cancelInterruptedGesture() }
        function onVisibleChanged() { if (!map.visible) map.cancelInterruptedGesture() }
        function onWindowChanged() { map.cancelInterruptedGesture() }
        function onDrawerOpenedChanged() { if (map.drawerOpened) gestures.cancelHandoff() }
        function onEditPointsOpenChanged() { if (map.editPointsOpen) gestures.cancelHandoff() }
        function onGesturesBlockedChanged() { if (map.gesturesBlocked) gestures.cancelHandoff() }
    }

    Connections {
        target: map.Window.window
        function onActiveChanged() {
            if (!map.Window.window.active)
                map.cancelInterruptedGesture()
        }
    }

    DragHandler {
        id: drag
        objectName: "testMapDragHandler"
        enabled: !map.drawerOpened && !map.editPointsOpen && !map.gesturesBlocked

        target: null
        onActiveChanged: {
            if (map.secondTapEligible) {
                if (active)
                    map.moveSecondTouch(centroid.position)
                return
            }
            if (active)
                map.cancelPendingMapTap()
            gestures.dragActiveChanged()
        }
        onActiveTranslationChanged: {
            if (map.secondTapEligible)
                map.moveSecondTouch(centroid.position)
            else
                gestures.dragMoved()
        }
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
                map.beginSecondTouch(point.pressPosition)
            } else if (!active && !secondTouch.active)
                map.finishSecondTouch()
            if (active && secondTouch.active) {
                map.cancelPendingMapTap()
                map.cancelSecondTouch()
            }
            gestures.touchActivityChanged()
        }
        onCanceled: {
            map.twoFingerTapCanceled = true
            if (map.pendingTapValid && map.pendingTapTouch)
                map.cancelPendingMapTap()
            map.cancelSecondTouch()
        }
        onPointChanged: {
            if (active)
                map.moveSecondTouch(point.position)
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
                map.beginSecondTouch(point.pressPosition)
            } else if (!active && !firstTouch.active)
                map.finishSecondTouch()
            if (active && firstTouch.active)
            {
                map.cancelPendingMapTap()
                map.cancelSecondTouch()
            }
            gestures.touchActivityChanged()
        }
        onCanceled: {
            map.twoFingerTapCanceled = true
            if (map.pendingTapValid && map.pendingTapTouch)
                map.cancelPendingMapTap()
            map.cancelSecondTouch()
        }
        onPointChanged: {
            if (active)
                map.moveSecondTouch(point.position)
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
            if (map.secondTapEligible)
                return
            map.selectMapPoint(point.position)
        }
        onTapped: eventPoint => {
            if (eventPoint.device.type === PointerDevice.TouchScreen && map.hadTwoTouches)
                return
            const device = eventPoint.device.type
            const distance = device === PointerDevice.TouchScreen
                             ? Qt.styleHints.touchDoubleTapDistance
                             : Qt.styleHints.mouseDoubleClickDistance
            if (device === PointerDevice.TouchScreen && map.secondTapEligible) {
                const slop = map.doubleTapSlop()
                if (!map.doubleTapDragging && Date.now() - map.secondTapDownTime < Qt.styleHints.mousePressAndHoldInterval
                        && map.physicalDistanceSquared(map.secondTapPressPosition, eventPoint.position) < slop * slop) {
                    map.cancelPendingMapTap()
                    map.zoomAt(eventPoint.position, 1)
                }
                map.cancelSecondTouch()
                return
            }
            if (map.pendingTapValid && device !== PointerDevice.TouchScreen && device === map.pendingTapDevice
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
            map.firstTapUpTime = Date.now()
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
