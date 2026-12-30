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
    property bool pinchHandoff: false
    property bool handoffAnchored: false
    property int pinchFirstId: -1
    property int pinchSecondId: -1
    property bool pinchContactsOwned: false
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
        if (pinchHandoff) {
            if (!firstTouchHandler.active && !secondTouchHandler.active) {
                if (handoffAnchored)
                    mapView.endGesture()
                pinchHandoff = false
                handoffAnchored = false
                mapGestureBegun = false
            }
        }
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
        if (pinchHandoff)
            return
        if (dragHandler.active && !pinchHandler.active && !placeGestureBlocked) {
            mapView.beginGesture(dragHandler.centroid.pressPosition)
            mapGestureBegun = true
        } else if (!dragHandler.active && !pinchHandler.active && mapGestureBegun) {
            mapView.endGesture()
            mapGestureBegun = false
        }
    }

    function dragMoved() {
        if (!pinchHandoff && dragHandler.active && !placeGestureBlocked && !pinchHandler.active && !(firstTouchHandler.active && secondTouchHandler.active))
            mapView.moveGesture(dragHandler.centroid.position)
    }

    function rawHandoffSample(id, position) {
        if (!pinchHandoff || pinchHandler.active || placeGestureBlocked || !mapView.enabled || !mapView.visible
                || mapView.drawerOpened || mapView.editPointsOpen
                || (id !== pinchFirstId && id !== pinchSecondId)
                || !((firstTouchHandler.active && firstTouchHandler.point.id === id)
                     || (secondTouchHandler.active && secondTouchHandler.point.id === id)))
            return
        if (!handoffAnchored) {
            mapView.beginGesture(position)
            handoffAnchored = true
            mapGestureBegun = true
        } else {
            mapView.moveGesture(position)
        }
    }

    function cancelHandoff() {
        if (pinchHandoff) {
            if (handoffAnchored)
                mapView.endGesture()
            pinchHandoff = false
            handoffAnchored = false
            mapGestureBegun = false
        }
        pinchContactsOwned = false
        pinchFirstId = -1
        pinchSecondId = -1
        twoFingerTapCanceled = true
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
            if (pinchHandoff && handoffAnchored)
                mapView.endGesture()
            pinchHandoff = false
            handoffAnchored = false
            pinchContactsOwned = firstTouchHandler.active && secondTouchHandler.active
                    && firstTouchHandler.point.id !== secondTouchHandler.point.id
                    && mapView.contains(firstTouchHandler.point.pressPosition)
                    && mapView.contains(secondTouchHandler.point.pressPosition)
            pinchFirstId = pinchContactsOwned ? firstTouchHandler.point.id : -1
            pinchSecondId = pinchContactsOwned ? secondTouchHandler.point.id : -1
            if (!placeGestureBlocked) {
                mapView.beginGesture(pinchHandler.centroid.position, false)
                mapGestureBegun = true
            }
        } else if (mapGestureBegun) {
            mapView.endGesture()
            mapGestureBegun = false
            if (pinchContactsOwned && !placeGestureBlocked && (firstTouchHandler.active || secondTouchHandler.active)) {
                pinchHandoff = true
            }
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
