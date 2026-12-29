import QtQuick

QtObject {
    id: coordinator
    required property var mapView
    required property var dragHandler
    required property var pinchHandler
    required property var firstTouchHandler
    required property var secondTouchHandler
    required property var placeActionsPanel
    required property bool measuring
    property double touchStarted: 0
    property bool hadTwoTouches: false
    property bool twoFingerTapCanceled: false
    property bool placeGestureBlocked: false
    property bool mapGestureBegun: false
    property point rulerFirst
    property point rulerSecond

    // Keep tracking passive touch points until the last finger is lifted, even
    // when an outside press dismisses the popup before the gesture ends.
    readonly property bool popupBlockingInput: mapView.blockingPopupVisible || placeActionsPanel.actionsSheetVisible
    onPopupBlockingInputChanged: updatePlaceGestureBlock()

    function updatePlaceGestureBlock() {
        if (popupBlockingInput
                && (dragHandler.active || pinchHandler.active || firstTouchHandler.active || secondTouchHandler.active)) {
            placeGestureBlocked = true
            twoFingerTapCanceled = true
        } else if (!dragHandler.active && !pinchHandler.active && !firstTouchHandler.active && !secondTouchHandler.active) {
            placeGestureBlocked = false
        }
    }

    function updateTapGesture() {
        if (firstTouchHandler.active && secondTouchHandler.active)
            hadTwoTouches = true
        if (!hadTwoTouches)
            return
        if (firstTouchHandler.active)
            rulerFirst = firstTouchHandler.point.position
        if (secondTouchHandler.active)
            rulerSecond = secondTouchHandler.point.position
        for (const handler of [firstTouchHandler, secondTouchHandler]) {
            if (handler.active && Math.hypot(handler.point.position.x - handler.point.pressPosition.x,
                                             handler.point.position.y - handler.point.pressPosition.y)
                    > Qt.styleHints.startDragDistance)
                twoFingerTapCanceled = true
        }
    }

    function touchActivityChanged() {
        updatePlaceGestureBlock()
        if (firstTouchHandler.active || secondTouchHandler.active) {
            if (!touchStarted) {
                touchStarted = Date.now()
                hadTwoTouches = false
                twoFingerTapCanceled = placeGestureBlocked
            }
            updateTapGesture()
            return
        }
        if (touchStarted && hadTwoTouches && !twoFingerTapCanceled
                && Date.now() - touchStarted < 200 && !measuring && !mapView.pickingRoutePoint)
            mapView.measureTwoFingerTap(rulerFirst, rulerSecond)
        touchStarted = 0
    }


    function dragActiveChanged() {
        updatePlaceGestureBlock()
        if (dragHandler.active && !pinchHandler.active && !placeGestureBlocked) {
            mapView.beginGesture(dragHandler.centroid.pressPosition)
            mapGestureBegun = true
        } else if (!dragHandler.active && !pinchHandler.active && mapGestureBegun) {
            mapView.endGesture()
            mapGestureBegun = false
        }
    }

    function dragMoved() {
        if (dragHandler.active && !placeGestureBlocked && !pinchHandler.active && !(firstTouchHandler.active && secondTouchHandler.active))
            mapView.moveGesture(dragHandler.centroid.position)
    }

    function updateTouchGesture() {
        if (!pinchHandler.active || placeGestureBlocked || !firstTouchHandler.active || !secondTouchHandler.active)
            return
        const first = firstTouchHandler.point.position
        const second = secondTouchHandler.point.position
        // Passive samples must belong to the same event as the active pinchHandler.
        if (Math.abs((first.x + second.x) / 2 - pinchHandler.centroid.position.x) > 0.01
                || Math.abs((first.y + second.y) / 2 - pinchHandler.centroid.position.y) > 0.01)
            return
        mapView.moveTwoFingerGesture(firstTouchHandler.point.pressPosition, secondTouchHandler.point.pressPosition,
                                 first, second, pinchHandler.activeScale, pinchHandler.activeRotation)
    }

    function pinchActiveChanged() {
        updatePlaceGestureBlock()
        if (pinchHandler.active) {
            twoFingerTapCanceled = true
            if (!placeGestureBlocked) {
                mapView.beginGesture(pinchHandler.centroid.position, false)
                mapGestureBegun = true
            }
        } else if (mapGestureBegun) {
            mapView.endGesture()
            mapGestureBegun = false
        }
    }

    function pinchUpdated() {
        if (!pinchHandler.active || placeGestureBlocked)
            return
        if (!firstTouchHandler.active && !secondTouchHandler.active)
            mapView.moveGesture(pinchHandler.centroid.position, Math.max(-4, Math.min(4, 1.5 * Math.log2(pinchHandler.activeScale))),
                            pinchHandler.activeRotation)
        else
            updateTouchGesture()
    }
}
