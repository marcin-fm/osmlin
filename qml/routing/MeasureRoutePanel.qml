pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Pane {
    id: panel
    objectName: "measureRoutePanel"

    required property MeasureRoute editor
    property ApplicationProfiles profiles
    required property bool canSave
    required property bool canNavigate
    required property var suggestedName
    property bool compactLayout: false
    property string inputMode: "append"
    readonly property bool inserting: inputMode === "before" || inputMode === "after"
    property bool insertedInMode: false
    readonly property bool editPointsOpen: optionsDialog.visible
    onInputModeChanged: insertedInMode = false

    signal closeRequested
    signal navigateRequested
    signal saveRequested(string name)

    function showSaveError(message: string) {
        saveError.text = message
    }

    function finishSaving() {
        const exitAfterSave = saveDialog.exitAfterSave
        saveDialog.close()
        panel.editor.markSaved()
        if (exitAfterSave)
            panel.closeRequested()
    }

    function openSaveDialog(exitAfterSave: bool) {
        saveDialog.exitAfterSave = exitAfterSave
        trackName.text = panel.suggestedName()
        saveError.text = ""
        saveDialog.open()
    }

    contentItem: ColumnLayout {
        RowLayout {
            Layout.fillWidth: true
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                text: qsTr("Plan a route")
            }
            QQC.ToolButton {
                objectName: "closeMeasureRoute"
                icon.name: "window-close"
                text: qsTr("Close")
                onClicked: {
                    if (!panel.editor.modified)
                        panel.closeRequested()
                    else if (panel.compactLayout)
                        discardDialog.open()
                    else
                        desktopDiscardDialog.open()
                }
            }
        }

        QQC.Label {
            objectName: "measurementDistance"
            Layout.fillWidth: true
            text: qsTr("%1 · %n point(s)", "", panel.editor.points.length)
                .arg(UnitFormatter.distance(panel.editor.distanceMeters,
                    panel.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters))
        }

        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: {
                switch (panel.inputMode) {
                case "move": return qsTr("Tap the new position.")
                case "before": return qsTr("Tap the map to add points before the original selection.")
                case "after": return qsTr("Tap the map to add points after the original selection.")
                default: return panel.editor.startingSegment ? qsTr("Tap the map to start the new segment.")
                    : qsTr("Tap the map to add a point.")
                }
            }
        }

        RowLayout {
            visible: panel.inputMode !== "append"

            QQC.Button {
                objectName: "cancelMeasurementInput"
                text: qsTr("Cancel")
                onClicked: panel.inputMode = "append"
            }
            QQC.Button {
                objectName: "finishMeasurementInsertion"
                visible: panel.inserting
                text: qsTr("Done")
                onClicked: panel.inputMode = "append"
            }
        }

        Flow {
            Layout.fillWidth: true
            visible: !panel.inserting
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "undoMeasureRoute"
                text: qsTr("Undo")
                enabled: panel.editor.canUndo
                onClicked: {
                    panel.inputMode = "append"
                    panel.editor.undo()
                }
            }
            QQC.Button {
                objectName: "redoMeasureRoute"
                text: qsTr("Redo")
                enabled: panel.editor.canRedo
                onClicked: {
                    panel.inputMode = "append"
                    panel.editor.redo()
                }
            }
            QQC.Button {
                objectName: "measurementRouting"
                text: panel.editor.routingProfile.length ? qsTr("Snap to roads") : qsTr("Straight line")
                onClicked: {
                    if (panel.editor.approximationWarningNeeded)
                        snapWarning.open()
                    else
                        panel.openRouting()
                }
            }
            QQC.Button {
                objectName: "approximateMeasurement"
                text: qsTr("Approximate track")
                enabled: panel.editor.points.length > 1 && !panel.editor.approximating
                onClicked: panel.openApproximation()
            }
            QQC.Button {
                objectName: "measurementEditPoints"
                text: qsTr("Options")
                enabled: panel.editor.points.length > 0
                onClicked: optionsDialog.open()
            }
            QQC.Button {
                objectName: "navigateMeasurement"
                text: qsTr("Directions")
                enabled: panel.canNavigate && panel.ready && panel.editor.points.length > 0
                onClicked: panel.navigateRequested()
            }
            QQC.Button {
                objectName: "saveMeasurement"
                text: qsTr("Save as new track")
                enabled: panel.canSave && panel.ready && panel.editor.points.length > 0
                onClicked: panel.openSaveDialog(false)
            }
        }

        QQC.Label {
            objectName: "measurementRoutingStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.Wrap
            text: panel.editor.calculating ? qsTr("Calculating route…") : panel.editor.routingError
        }
        QQC.ProgressBar {
            objectName: "measurementRoutingProgress"
            Layout.fillWidth: true
            visible: panel.editor.calculating
            value: panel.editor.routingProgress
        }
        QQC.Button {
            objectName: "cancelMeasurementRouting"
            visible: panel.editor.calculating
            text: qsTr("Cancel calculation")
            onClicked: panel.editor.cancelRouting()
        }
        QQC.Button {
            objectName: "retryMeasurementRouting"
            visible: !panel.editor.calculating && panel.editor.routingError.length > 0
            text: qsTr("Retry")
            onClicked: panel.editor.retryRouting()
        }
        QQC.Label {
            objectName: "measurementRecalculationStatus"
            Layout.fillWidth: true
            visible: !panel.editor.calculating && text.length > 0
            wrapMode: Text.Wrap
            text: panel.editor.recalculationError
        }
        QQC.Button {
            objectName: "retryMeasurementRecalculation"
            visible: !panel.editor.calculating && panel.editor.recalculationError.length > 0
            enabled: panel.editor.canRecalculate
            text: qsTr("Retry recalculation")
            onClicked: panel.editor.recalculateAll()
        }
    }

    readonly property bool ready: !editor.calculating && !editor.routingError.length
                                  && !editor.approximating && !editor.approximationPreview

    function openRouting() {
        profile.currentIndex = profile.indexOfValue(panel.editor.routingProfile)
        scope.currentIndex = panel.editor.points.length > 1 ? 1 : 0
        routingDialog.open()
    }

    function openApproximation() {
        const index = approximationProfile.indexOfValue(panel.editor.routingProfile)
        approximationProfile.currentIndex = index >= 0 ? index : approximationProfile.indexOfValue("car")
        approximationDistance.value = 50
        approximationDialog.open()
    }

    QQC.Dialog {
        id: snapWarning
        objectName: "measurementSnapWarning"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Attach track to roads?")
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("This recorded track can be approximated to roads or connected with straight lines.")
            }
            QQC.Button {
                objectName: "measurementAttachRoads"
                Layout.fillWidth: true
                text: qsTr("Attach to roads")
                onClicked: {
                    snapWarning.close()
                    panel.openApproximation()
                }
            }
            QQC.Button {
                objectName: "measurementConnectStraight"
                Layout.fillWidth: true
                text: qsTr("Connect with straight lines")
                onClicked: {
                    if (panel.editor.connectTrackStraight())
                        snapWarning.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: approximationDialog
        objectName: "measurementApproximationDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Approximate track")
        modal: true
        closePolicy: QQC.Popup.CloseOnEscape
        property bool pendingCalculation: false
        onOpened: recalculate()
        onClosed: {
            pendingCalculation = false
            panel.editor.cancelApproximation()
        }

        function recalculate() {
            if (!opened || approximationProfile.count === 0)
                return
            pendingCalculation = true
            panel.editor.cancelApproximation()
            if (!panel.editor.approximating) {
                pendingCalculation = false
                panel.editor.previewApproximation(approximationProfile.currentValue, approximationDistance.value)
            }
        }

        Connections {
            target: panel.editor
            function onChanged() {
                if (approximationDialog.opened && approximationDialog.pendingCalculation
                    && !panel.editor.approximating) {
                    approximationDialog.pendingCalculation = false
                    panel.editor.previewApproximation(approximationProfile.currentValue, approximationDistance.value)
                }
            }
        }

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: approximationProfile
                objectName: "approximationProfile"
                Layout.fillWidth: true
                Accessible.name: qsTr("Routing profile")
                textRole: "name"
                valueRole: "id"
                model: panel.editor.routingProfiles.filter(profile => profile.offlineRouter)
                onActivated: approximationDialog.recalculate()
            }
            QQC.Label { text: qsTr("Threshold distance: %1 m").arg(approximationDistance.value) }
            QQC.Slider {
                id: approximationDistance
                objectName: "approximationDistance"
                Layout.fillWidth: true
                Accessible.name: qsTr("Threshold distance (m)")
                from: 0
                to: 100
                stepSize: 5
                snapMode: QQC.Slider.SnapAlways
                value: 50
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) {
                        increase()
                    } else if (event.key === Qt.Key_Minus) {
                        decrease()
                    } else {
                        return
                    }
                    event.accepted = true
                    approximationDialog.recalculate()
                }
                onMoved: if (!pressed) approximationDialog.recalculate()
                onPressedChanged: if (!pressed) approximationDialog.recalculate()
            }
            QQC.ProgressBar {
                objectName: "approximationProgress"
                Layout.fillWidth: true
                visible: panel.editor.approximating
                value: panel.editor.approximationProgress
            }
            QQC.Label {
                objectName: "approximationStatus"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: panel.editor.approximating ? qsTr("Calculating…") : panel.editor.approximationError
            }
            RowLayout {
                QQC.Button {
                    objectName: "cancelApproximation"
                    text: qsTr("Cancel")
                    onClicked: approximationDialog.close()
                }
                QQC.Button {
                    objectName: "applyApproximation"
                    text: qsTr("Apply")
                    enabled: !panel.editor.approximating && panel.editor.approximationPreview
                    onClicked: {
                        if (panel.editor.applyApproximation())
                            approximationDialog.close()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: routingDialog
        objectName: "measurementRoutingDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Route between points")
        modal: true
        standardButtons: QQC.Dialog.Cancel

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: profile
                objectName: "measurementRouteProfile"
                Layout.fillWidth: true
                Accessible.name: qsTr("Routing profile")
                textRole: "name"
                valueRole: "id"
                model: [{ name: qsTr("Straight line"), id: "" }].concat(
                    panel.editor.routingProfiles.filter(profile => profile.offlineRouter))
            }
            QQC.ComboBox {
                id: scope
                objectName: "measurementRouteScope"
                Layout.fillWidth: true
                Accessible.name: qsTr("Apply to")
                textRole: "label"
                valueRole: "value"
                model: {
                    const choices = [
                        { label: qsTr("New points"), value: MeasureRoute.NewPoints }
                    ]
                    if (panel.editor.points.length > 1)
                        choices.push({ label: qsTr("Entire route"), value: MeasureRoute.EntireRoute })
                    if (panel.editor.pointRoutingRestricted)
                        return choices
                    const hasIncomingLeg = panel.editor.hasLegAt(panel.editor.selectedIndex, true)
                    const hasOutgoingLeg = panel.editor.hasLegAt(panel.editor.selectedIndex, false)
                    if (hasIncomingLeg)
                        choices.push({ label: qsTr("Before selected point"), value: MeasureRoute.BeforePoint })
                    if (hasOutgoingLeg)
                        choices.push({ label: qsTr("After selected point"), value: MeasureRoute.AfterPoint })
                    if (hasIncomingLeg)
                        choices.push({ label: qsTr("Previous leg only"), value: MeasureRoute.IncomingLeg })
                    if (hasOutgoingLeg)
                        choices.push({ label: qsTr("Next leg only"), value: MeasureRoute.OutgoingLeg })
                    return choices
                }
            }
            QQC.Button {
                objectName: "recalculateMeasurementRoute"
                Layout.fillWidth: true
                text: qsTr("Recalculate route")
                enabled: panel.editor.canRecalculate
                onClicked: {
                    panel.editor.recalculateAll()
                    routingDialog.close()
                }
            }
            QQC.Button {
                objectName: "applyMeasurementRouting"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Apply")
                onClicked: {
                    panel.editor.setRoutingProfile(profile.currentValue, scope.currentValue)
                    routingDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: optionsDialog
        objectName: "measurementOptions"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Edit points")
        modal: true
        standardButtons: QQC.Dialog.Close

        contentItem: ColumnLayout {
            QQC.ComboBox {
                id: pointSelection
                objectName: "measurementPointSelection"
                Layout.fillWidth: true
                Accessible.name: qsTr("Point")
                model: panel.editor.points.map((point, index) =>
                    qsTr("%1. %2, %3").arg(index + 1).arg(point.y.toFixed(5)).arg(point.x.toFixed(5)))
                currentIndex: panel.editor.selectedIndex
                onActivated: panel.editor.selectedIndex = currentIndex
            }
            RowLayout {
                QQC.Button {
                    objectName: "measurementMovePointUp"
                    text: qsTr("Move earlier")
                    enabled: panel.editor.canReorderPoint(panel.editor.selectedIndex, panel.editor.selectedIndex - 1)
                    onClicked: panel.editor.reorderPoint(panel.editor.selectedIndex, panel.editor.selectedIndex - 1)
                }
                QQC.Button {
                    objectName: "measurementMovePointDown"
                    text: qsTr("Move later")
                    enabled: panel.editor.canReorderPoint(panel.editor.selectedIndex, panel.editor.selectedIndex + 1)
                    onClicked: panel.editor.reorderPoint(panel.editor.selectedIndex, panel.editor.selectedIndex + 1)
                }
            }
            QQC.ItemDelegate {
                objectName: "measurementReorderPoints"
                Layout.fillWidth: true
                enabled: panel.editor.points.length > 1
                text: qsTr("Reorder points")
                onClicked: {
                    optionsDialog.close()
                    reorderDialog.open()
                }
            }
            Repeater {
                model: [
                    { mode: "move", label: qsTr("Move") },
                    { mode: "before", label: qsTr("Add before") },
                    { mode: "after", label: qsTr("Add after") }
                ]
                QQC.ItemDelegate {
                    required property var modelData
                    objectName: "measurementInput-" + modelData.mode
                    Layout.fillWidth: true
                    enabled: panel.editor.selectedIndex >= 0
                    text: modelData.label
                    onClicked: {
                        panel.inputMode = modelData.mode
                        optionsDialog.close()
                    }
                }
            }
            QQC.ItemDelegate {
                objectName: "measurementSegmentOptions"
                Layout.fillWidth: true
                enabled: panel.editor.selectedIndex >= 0
                text: qsTr("Edit segments")
                onClicked: {
                    optionsDialog.close()
                    segmentDialog.open()
                }
            }
            QQC.ItemDelegate {
                objectName: "removeMeasurementPoint"
                Layout.fillWidth: true
                enabled: panel.editor.selectedIndex >= 0
                text: qsTr("Delete point")
                onClicked: {
                    panel.editor.removePoint(panel.editor.selectedIndex)
                    optionsDialog.close()
                }
            }
            QQC.ItemDelegate {
                Layout.fillWidth: true
                enabled: panel.editor.points.length > 1
                objectName: "reverseMeasurementPoints"
                text: qsTr("Reverse points")
                onClicked: {
                    panel.editor.reverse()
                    optionsDialog.close()
                }
            }
            QQC.ItemDelegate {
                objectName: "clearMeasurement"
                Layout.fillWidth: true
                text: qsTr("Clear all")
                onClicked: {
                    panel.inputMode = "append"
                    panel.editor.clear()
                    optionsDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: reorderDialog
        objectName: "measurementReorderDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        height: Math.min(QQC.Overlay.overlay.height - 16, Kirigami.Units.gridUnit * 24)
        title: qsTr("Reorder points")
        modal: true
        onOpened: {
            if (panel.editor.selectedIndex < 0)
                panel.editor.selectedIndex = 0
            reorderList.positionViewAtIndex(panel.editor.selectedIndex, ListView.Contain)
            reorderList.forceActiveFocus()
        }
        onClosed: reorderDrag.reset()

        function movePoint(from, to) {
            if (!panel.editor.reorderPoint(from, to))
                return false
            // The points snapshot was replaced. Keep the moved point visible.
            reorderList.forceLayout()
            reorderList.positionViewAtIndex(to, ListView.Contain)
            return true
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                id: reorderEarlier
                objectName: "measurementReorderEarlier"
                text: qsTr("Move earlier")
                Accessible.name: text
                focusPolicy: Qt.StrongFocus
                enabled: panel.editor.selectedIndex > 0
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    const hadFocus = activeFocus
                    const from = panel.editor.selectedIndex
                    if (reorderDialog.movePoint(from, from - 1) && hadFocus && !enabled)
                        reorderLater.forceActiveFocus()
                }
            }
            QQC.Button {
                id: reorderLater
                objectName: "measurementReorderLater"
                text: qsTr("Move later")
                Accessible.name: text
                focusPolicy: Qt.StrongFocus
                enabled: panel.editor.selectedIndex >= 0
                         && panel.editor.selectedIndex < panel.editor.points.length - 1
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    const hadFocus = activeFocus
                    const from = panel.editor.selectedIndex
                    if (reorderDialog.movePoint(from, from + 1) && hadFocus && !enabled)
                        reorderEarlier.forceActiveFocus()
                }
            }
            QQC.Button {
                objectName: "measurementCloseReorder"
                text: qsTr("Close")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: reorderDialog.close()
            }
        }

        contentItem: Item {
            ListView {
                id: reorderList
                objectName: "measurementReorderList"
                anchors.fill: parent
                clip: true
                model: panel.editor.points
                activeFocusOnTab: true
                keyNavigationEnabled: false
                onModelChanged: reorderDrag.reset()
                QQC.ScrollBar.vertical: QQC.ScrollBar {}

                function selectPoint(index) {
                    if (index >= 0 && index < count) {
                        panel.editor.selectedIndex = index
                        positionViewAtIndex(index, ListView.Contain)
                    }
                }

                Keys.onUpPressed: selectPoint(panel.editor.selectedIndex - 1)
                Keys.onDownPressed: selectPoint(panel.editor.selectedIndex + 1)
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        selectPoint(event.key === Qt.Key_Home ? 0 : count - 1)
                        event.accepted = true
                    }
                }

                delegate: QQC.ItemDelegate {
                    required property int index
                    required property point modelData
                    objectName: "measurementReorderPoint-" + index
                    width: reorderList.width
                    rightPadding: reorderDrag.width
                    activeFocusOnTab: false
                    highlighted: reorderDrag.dropIndex >= 0
                        ? reorderDrag.dropIndex === index
                        : panel.editor.selectedIndex === index
                    text: qsTr("%1. %2, %3").arg(index + 1)
                        .arg(modelData.y.toFixed(5)).arg(modelData.x.toFixed(5))
                    Accessible.role: Accessible.ListItem
                    Accessible.name: text
                    Accessible.selected: panel.editor.selectedIndex === index
                    Accessible.onPressAction: clicked()
                    onClicked: reorderList.selectPoint(index)

                    QQC.Label {
                        anchors.right: parent.right
                        width: reorderDrag.width
                        height: parent.height
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: "☰"
                        Accessible.ignored: true
                    }
                }
            }

            // Keep the grab on the viewport when the source row scrolls away.
            MouseArea {
                id: reorderDrag
                objectName: "measurementReorderDrag"
                anchors.right: parent.right
                width: Kirigami.Units.gridUnit * 3
                height: parent.height
                preventStealing: true
                property int sourceIndex: -1
                property int dropIndex: -1
                readonly property real edge: Math.min(Kirigami.Units.gridUnit * 2, height / 3)
                readonly property bool insideList: containsPoint(mouseX, mouseY)

                function containsPoint(x, y) {
                    return y >= 0 && y < height && x >= width - reorderList.width && x < width
                }

                function indexAtPointer(x, y) {
                    if (!containsPoint(x, y))
                        return -1
                    const point = mapToItem(reorderList.contentItem, x, y)
                    return reorderList.indexAt(point.x, point.y)
                }

                function reset() {
                    sourceIndex = -1
                    dropIndex = -1
                }

                onPressed: function(mouse) {
                    reorderList.cancelFlick()
                    sourceIndex = indexAtPointer(mouse.x, mouse.y)
                    dropIndex = sourceIndex
                    mouse.accepted = sourceIndex >= 0
                }
                onPositionChanged: function(mouse) {
                    if (sourceIndex >= 0) dropIndex = indexAtPointer(mouse.x, mouse.y)
                }
                onReleased: function(mouse) {
                    const from = sourceIndex
                    const to = indexAtPointer(mouse.x, mouse.y)
                    reset()
                    reorderDialog.movePoint(from, to)
                }
                onCanceled: reset()

                Timer {
                    interval: 16
                    repeat: true
                    running: reorderDrag.sourceIndex >= 0 && reorderDrag.insideList
                        && (reorderDrag.mouseY < reorderDrag.edge || reorderDrag.mouseY >= reorderDrag.height - reorderDrag.edge)
                    onTriggered: {
                        const minimum = reorderList.originY
                        const maximum = minimum + Math.max(0, reorderList.contentHeight - reorderList.height)
                        const step = Kirigami.Units.gridUnit / 3
                        const offset = reorderDrag.mouseY < reorderDrag.edge ? -step : step
                        reorderList.contentY = Math.max(minimum, Math.min(maximum, reorderList.contentY + offset))
                        reorderDrag.dropIndex = reorderDrag.indexAtPointer(reorderDrag.mouseX, reorderDrag.mouseY)
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: segmentDialog
        objectName: "measurementSegmentDialog"
        readonly property int selectedPoint: panel.editor.selectedIndex
        readonly property bool innerBoundary: panel.editor.canEditPoint(selectedPoint, MeasureRoute.JoinSegments)
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Edit segments")
        modal: true
        standardButtons: QQC.Dialog.Close

        contentItem: ColumnLayout {
            Repeater {
                model: [
                    { id: "TrimBefore", operation: MeasureRoute.TrimBefore, label: qsTr("Trim before") },
                    { id: "TrimAfter", operation: MeasureRoute.TrimAfter, label: qsTr("Trim after") },
                    { id: "SplitBefore", operation: MeasureRoute.SplitBefore, label: qsTr("Split before") },
                    { id: "SplitAfter", operation: MeasureRoute.SplitAfter, label: qsTr("Split after") },
                    { id: "JoinSegments", operation: MeasureRoute.JoinSegments, label: qsTr("Join segments") },
                    { id: "NewSegment", operation: MeasureRoute.NewSegment, label: qsTr("Add new segment") }
                ]
                QQC.ItemDelegate {
                    required property var modelData
                    objectName: "measurement" + modelData.id
                    Layout.fillWidth: true
                    visible: {
                        switch (modelData.operation) {
                        case MeasureRoute.TrimBefore:
                        case MeasureRoute.TrimAfter:
                            return true
                        case MeasureRoute.NewSegment:
                            return segmentDialog.selectedPoint > 0
                                && segmentDialog.selectedPoint === panel.editor.points.length - 1
                        case MeasureRoute.JoinSegments:
                            return segmentDialog.selectedPoint > 0
                                && segmentDialog.selectedPoint < panel.editor.points.length - 1
                                && segmentDialog.innerBoundary
                        default:
                            return segmentDialog.selectedPoint > 0
                                && segmentDialog.selectedPoint < panel.editor.points.length - 1
                                && !segmentDialog.innerBoundary
                        }
                    }
                    enabled: panel.editor.canEditPoint(segmentDialog.selectedPoint, modelData.operation)
                    text: modelData.label
                    onClicked: {
                        if (panel.editor.editPoint(panel.editor.selectedIndex, modelData.operation)) {
                            panel.inputMode = "append"
                            segmentDialog.close()
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: saveDialog
        objectName: "saveMeasurementDialog"
        property bool exitAfterSave: false
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Save as new track")
        modal: true
        standardButtons: QQC.Dialog.Cancel

        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("A new track will be created. Existing tracks will not be changed.")
            }
            QQC.TextField {
                id: trackName
                objectName: "measurementTrackName"
                Layout.fillWidth: true
                Accessible.name: qsTr("Track name")
                onAccepted: if (panel.ready && text.trim().length) panel.saveRequested(text)
            }
            Kirigami.InlineMessage {
                id: saveError
                objectName: "measurementSaveError"
                Layout.fillWidth: true
                visible: text.length > 0
                type: Kirigami.MessageType.Error
                text: ""
            }
            QQC.Button {
                objectName: "confirmSaveMeasurement"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Save")
                enabled: panel.ready && trackName.text.trim().length > 0
                onClicked: panel.saveRequested(trackName.text)
            }
        }
    }

    QQC.Dialog {
        id: desktopDiscardDialog
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(panel.width - 16, Kirigami.Units.gridUnit * 22)
        title: qsTr("Discard changes?")
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: panel.closeRequested()
    }

    QQC.Dialog {
        id: discardDialog
        objectName: "discardMeasurementDialog"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        margins: 0
        padding: 16
        title: qsTr("Exit without saving?")
        modal: true
        focus: true
        onAboutToShow: exitScroll.contentY = 0
        onAccepted: panel.closeRequested()

        readonly property color actionColor: Kirigami.Theme.backgroundColor.hslLightness < 0.5
            ? "#e09a38" : "#965900"

        component ExitButton: QQC.Button {
            id: control
            property bool primary: false
            Layout.fillWidth: true
            Layout.minimumHeight: 36
            background: Rectangle {
                radius: 4
                color: control.primary && control.enabled ? discardDialog.actionColor
                                                          : Qt.alpha(Kirigami.Theme.textColor, 0.09)
                opacity: control.down ? 0.75 : 1
                border.color: Kirigami.Theme.textColor
                border.width: control.visualFocus ? 1 : 0
            }
            contentItem: QQC.Label {
                text: control.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.bold: true
                color: !control.enabled ? Kirigami.Theme.disabledTextColor
                    : control.primary ? (discardDialog.actionColor.hslLightness > 0.5 ? "#201a12" : "white")
                                      : discardDialog.actionColor
            }
        }

        header: QQC.Label {
            text: discardDialog.title
            font.bold: true
            font.pixelSize: 16
            padding: 16
            bottomPadding: 0
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }

        contentItem: Flickable {
            id: exitScroll
            implicitHeight: exitContent.implicitHeight
            contentWidth: width
            contentHeight: exitContent.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            ColumnLayout {
                id: exitContent
                width: exitScroll.width
                spacing: 16
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("Discard all changes in the planned route?")
                    wrapMode: Text.Wrap
                }
                ExitButton {
                    objectName: "exitMeasurement"
                    Layout.topMargin: 12
                    text: qsTr("Exit")
                    onClicked: discardDialog.accept()
                }
                ExitButton {
                    objectName: "saveBeforeExitingMeasurement"
                    primary: true
                    text: qsTr("Save")
                    enabled: panel.canSave && panel.ready && panel.editor.points.length > 0
                    onClicked: {
                        discardDialog.close()
                        panel.openSaveDialog(true)
                    }
                }
                ExitButton {
                    objectName: "cancelExitMeasurement"
                    text: qsTr("Cancel")
                    onClicked: discardDialog.reject()
                }
            }
        }
    }
}
