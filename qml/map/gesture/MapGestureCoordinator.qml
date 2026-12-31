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
    property int rawContactCount: 0
    property int rawSingleId: -1
    property var cachedPair: null
    function cacheRawPair(a, b, firstStart, secondStart, first, second) {
        cachedPair = [a, b, firstStart, secondStart, first, second]
    }
    property bool fallbackActivated: false
    property int fallbackA: -1
    property int fallbackB: -1
    property point fallbackFirst
    property point fallbackSecond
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
            if (rawContactCount !== 1 || (rawSingleId !== pinchFirstId && rawSingleId !== pinchSecondId)) {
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
                || rawContactCount !== 1 || rawSingleId !== id)
            return
        if (!handoffAnchored) {
            mapView.beginGesture(position)
            handoffAnchored = true
            mapGestureBegun = true
        } else {
            mapView.moveGesture(position)
        }
    }

    function rawContactsChanged(count, singleId) {
        rawContactCount = count
        rawSingleId = singleId
        if (pinchHandoff && (count !== 1 || (singleId !== pinchFirstId && singleId !== pinchSecondId)))
            cancelHandoff()
    }

    function cancelHandoff() {
        if (pinchHandoff) {
            if (handoffAnchored)
                mapView.endGesture()
            pinchHandoff = false
            handoffAnchored = false
            mapGestureBegun = false
        }
        cachedPair = null
        fallbackActivated = false
        fallbackA = -1
        fallbackB = -1
        pinchContactsOwned = false
        pinchFirstId = -1
        pinchSecondId = -1
        twoFingerTapCanceled = true
    }

    function rawPairSample(a, b, firstStart, secondStart, first, second) {
        if (!pinchHandler.active || placeGestureBlocked || !mapView.enabled || !mapView.visible
                || mapView.drawerOpened || mapView.editPointsOpen || a === b
                || (firstTouchHandler.active && secondTouchHandler.active))
            return
        if (!mapView.contains(firstStart) || !mapView.contains(secondStart))
            return
        if (Math.abs((first.x + second.x) / 2 - pinchHandler.centroid.position.x) > 0.01
                || Math.abs((first.y + second.y) / 2 - pinchHandler.centroid.position.y) > 0.01)
            return
        if (fallbackA !== a || fallbackB !== b) {
            fallbackA = a
            fallbackB = b
            fallbackActivated = false
        }
        pinchContactsOwned = true
        pinchFirstId = a
        pinchSecondId = b
        if (!fallbackActivated) {
            // Approximation: fresh pair movement relative to platform drag distance.
            // Unlike Qt's private recognizer this does not use point velocity.
            const threshold = Qt.styleHints.startDragDistance
            const firstDx = first.x - firstStart.x
            const firstDy = first.y - firstStart.y
            const secondDx = second.x - secondStart.x
            const secondDy = second.y - secondStart.y
            if (Math.max(Math.abs(firstDx), Math.abs(firstDy), Math.abs(secondDx), Math.abs(secondDy)) <= threshold)
                return
            fallbackFirst = first
            fallbackSecond = second
            fallbackActivated = true
            mapView.endGesture()
            mapView.beginGesture(Qt.point((first.x + second.x) / 2, (first.y + second.y) / 2), false)
        }
        const initialX = fallbackSecond.x - fallbackFirst.x
        const initialY = fallbackSecond.y - fallbackFirst.y
        const currentX = second.x - first.x
        const currentY = second.y - first.y
        const length = Math.hypot(initialX, initialY)
        if (length <= 0)
            return
        const scale = Math.hypot(currentX, currentY) / length
        const rotation = (Math.atan2(currentY, currentX) - Math.atan2(initialY, initialX)) * 180 / Math.PI
        mapView.moveTwoFingerGesture(fallbackFirst, fallbackSecond, first, second, scale, rotation)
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
            fallbackActivated = false
            fallbackA = -1
            fallbackB = -1
            mapView.endGesture()
            mapGestureBegun = false
            if (pinchContactsOwned && !placeGestureBlocked && rawContactCount === 1
                    && (rawSingleId === pinchFirstId || rawSingleId === pinchSecondId)) {
                pinchHandoff = true
            }
        }
    }

    function pinchUpdated() {
        if (cachedPair && pinchHandler.active && !(firstTouchHandler.active && secondTouchHandler.active))
            rawPairSample(...cachedPair)
        if (!pinchHandler.active || placeGestureBlocked)
            return
        if (!firstTouchHandler.active && !secondTouchHandler.active)
            mapView.moveGesture(pinchHandler.centroid.position, Math.max(-4, Math.min(4, 1.5 * Math.log2(pinchHandler.activeScale))),
                            pinchHandler.activeRotation)
        else
            updateTouchGesture()
    }
}
