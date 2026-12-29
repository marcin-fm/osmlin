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

    Accessible.role: map.navigationInfo?.enabled ? Accessible.Button : Accessible.Pane
    Accessible.name: qsTranslate("Main", "Map")
    Accessible.description: map.navigationInfo?.enabled
                            ? qsTranslate("Main", "Activate to announce navigation information.") : ""
    onMapPointSelected: location => map.placeActionsPanel.show(location, "", "", false)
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
        onActiveChanged: gestures.dragActiveChanged()
        onActiveTranslationChanged: gestures.dragMoved()
    }

    PointHandler {
        id: firstTouch
        objectName: "testMapFirstTouchHandler"
        acceptedDevices: PointerDevice.TouchScreen
        target: null
        onActiveChanged: gestures.touchActivityChanged()
        onCanceled: map.twoFingerTapCanceled = true
        onPointChanged: {
            gestures.updateTapGesture()
            gestures.updateTouchGesture()
        }
    }

    PointHandler {
        id: secondTouch
        objectName: "testMapSecondTouchHandler"
        acceptedDevices: PointerDevice.TouchScreen
        target: null
        onActiveChanged: gestures.touchActivityChanged()
        onCanceled: map.twoFingerTapCanceled = true
        onPointChanged: {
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
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable
                 && !map.pickingRoutePoint
        onLongPressed: {
            const selectCenter = map.navigationInfo?.enabled && map.location?.following
            map.selectMapPoint(selectCenter ? Qt.point(map.width / 2, map.height / 2) : point.position)
        }
        onTapped: eventPoint => {
            map.forceActiveFocus()
            if (map.navigationInfo?.enabled) {
                map.navigationInfo.requestNavigationHint()
            } else {
                map.selectPoi(eventPoint.position)
            }
        }
    }

    TapHandler {
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable && map.distanceByTap && !map.pickingRoutePoint
                 && !map.navigationInfo?.enabled
        exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
        onSingleTapped: eventPoint => {
            if (!map.hadTwoTouches || eventPoint.device.type !== PointerDevice.TouchScreen)
                map.measureTap(eventPoint.position)
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
        enabled: !map.gesturesBlocked && !map.measuring && map.mapAvailable
                 && map.routePlanner.state !== RoutePlanner.PickStart
                 && map.routePlanner.state !== RoutePlanner.PickDestination
        onTapped: eventPoint => map.selectMapPoint(eventPoint.position)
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
