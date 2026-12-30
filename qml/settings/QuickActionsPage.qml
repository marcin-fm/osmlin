pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: quickSettings
    objectName: "quickActionsPage"

    required property ApplicationProfiles profiles
    required property Tracks tracks
    required property TrackRecorder recorder
    required property BundledPlugins plugins
    readonly property var keyboardKeys: [
        { name: qsTranslate("Main", "Up"), key: "Up" }, { name: qsTranslate("Main", "Down"), key: "Down" },
        { name: qsTranslate("Main", "Left"), key: "Left" }, { name: qsTranslate("Main", "Right"), key: "Right" },
        { name: "+", key: "Plus" }, { name: "=", key: "Equals" }, { name: "−", key: "Minus" },
        { name: "C", key: "C" }, { name: "D", key: "D" },
        { name: "N", key: "N" }, { name: "S", key: "S" }
    ]
    readonly property var keyboardChoices: [
        { id: "", name: qsTranslate("Main", "None") },
        { id: "scrollUp", name: qsTranslate("Main", "Scroll up") }, { id: "scrollDown", name: qsTranslate("Main", "Scroll down") },
        { id: "scrollLeft", name: qsTranslate("Main", "Scroll left") }, { id: "scrollRight", name: qsTranslate("Main", "Scroll right") },
        { id: "zoomIn", name: qsTranslate("Main", "Zoom in") }, { id: "zoomOut", name: qsTranslate("Main", "Zoom out") },
        { id: "myLocation", name: qsTranslate("Main", "To my location") },
        { id: "orientation", name: qsTranslate("Main", "Change map orientation") },
        { id: "navigation", name: qsTranslate("Main", "Navigation") }, { id: "search", name: qsTranslate("Main", "Search") },
        { id: "navigationStartStop", name: qsTranslate("Main", "Start or stop navigation") },
        { id: "navigationPauseResume", name: qsTranslate("Main", "Pause or resume navigation") }
    ]
    required property var quickActionChoices
    required property var quickActionName
    required property var mapActionOptions
    property bool showActions: false
    property var pendingActionAnchor: null
    property bool adjustingActionAnchor: false
    signal closeRequested
    signal chooseSimulationTrackRequested
    function settleActionAnchor(): void {
        const button = pendingActionAnchor
        if (!button)
            return
        const viewport = flickable
        if (viewport.dragging || viewport.moving || viewport.contentY !== button.anchorContentY) {
            pendingActionAnchor = null
            return
        }
        const newY = button.mapToItem(viewport.contentItem, 0, 0).y
        const delta = newY - button.anchorY
        if (Math.abs(delta) < 0.01)
            return
        const minimum = viewport.originY - viewport.topMargin
        const maximum = Math.max(minimum, viewport.originY + viewport.contentHeight
                                 - viewport.height + viewport.bottomMargin)
        const target = Math.max(minimum, button.anchorContentY + delta)
        if (target > maximum + 0.01)
            return
        pendingActionAnchor = null
        adjustingActionAnchor = true
        viewport.contentY = target
        adjustingActionAnchor = false
    }
    Connections {
        target: quickSettings.flickable
        function onMovementStarted() { quickSettings.pendingActionAnchor = null }
        function onContentYChanged() {
            if (!quickSettings.adjustingActionAnchor)
                quickSettings.pendingActionAnchor = null
        }
        function onContentHeightChanged() { quickSettings.settleActionAnchor() }
    }
    function updateMapQuickActionChoice(actionId: string, choiceId: string, checked: bool): void {
        let choices = quickSettings.profiles.mapQuickActionChoices(actionId)
        if (checked && !choices.includes(choiceId)) choices.push(choiceId)
        else if (!checked) choices = choices.filter(value => value !== choiceId)
        quickSettings.profiles.setMapQuickActionChoices(actionId, choices)
    }
    title: qsTranslate("Main", "Quick actions")
    Component.onCompleted: {
        if (showActions) {
            Qt.callLater(() => {
                const y = addActionLabel.mapToItem(quickSettings.flickable.contentItem, 0, 0).y
                quickSettings.flickable.contentY = Math.max(quickSettings.flickable.originY,
                    Math.min(y, quickSettings.flickable.originY
                             + quickSettings.flickable.contentHeight - quickSettings.flickable.height))
            })
        }
    }
    actions: Kirigami.Action {
        text: qsTranslate("Main", "Back")
        icon.name: "go-previous"
        onTriggered: quickSettings.closeRequested()
    }
    ColumnLayout {
        QQC.Switch {
            objectName: "quickActionsEnabled"
            text: qsTranslate("Main", "Show quick action button")
            checked: quickSettings.profiles.quickActionsEnabled
            onToggled: quickSettings.profiles.quickActionsEnabled = checked
        }
        QQC.Label { text: qsTranslate("Main", "Keyboard and controller buttons"); font.bold: true }
        QQC.ComboBox {
            id: inputDeviceProfile
            objectName: "inputDeviceProfile"
            Layout.fillWidth: true
            model: [
                { id: "keyboard", name: qsTranslate("Main", "Keyboard") },
                { id: "parrot", name: qsTranslate("Main", "Parrot") },
                { id: "wunderlinq", name: qsTranslate("Main", "WunderLINQ") }
            ]
            textRole: "name"
            valueRole: "id"
            currentIndex: model.findIndex(device => device.id === quickSettings.profiles.inputDeviceProfile)
            onActivated: quickSettings.profiles.setInputDeviceProfile(currentValue)
            Connections {
                target: quickSettings.flickable
                function onMovementStarted() { inputDeviceProfile.popup.close() }
            }
        }
        QQC.Label {
            visible: quickSettings.profiles.inputDeviceProfile === "wunderlinq"
            text: qsTranslate("Main", "Opening the WunderLINQ data grid is not supported on Linux.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        Repeater {
            model: quickSettings.keyboardKeys
            delegate: RowLayout {
                required property var modelData
                QQC.Label { text: parent.modelData.name; Layout.preferredWidth: 60 }
                QQC.ComboBox {
                    objectName: "keyboardAction-" + parent.modelData.key
                    Layout.fillWidth: true
                    model: quickSettings.keyboardChoices
                    textRole: "name"
                    valueRole: "id"
                    currentIndex: quickSettings.keyboardChoices.findIndex(choice =>
                        choice.id === quickSettings.profiles.keyboardActions[parent.modelData.key])
                    onActivated: quickSettings.profiles.setKeyboardAction(parent.modelData.key, currentValue)
                }
            }
        }
        Repeater {
            model: quickSettings.profiles.quickActions
            delegate: RowLayout {
                id: quickActionRow
                required property string modelData
                required property int index
                QQC.Label { text: quickSettings.quickActionName(parent.modelData); Layout.fillWidth: true }
                QQC.Label {
                    text: "☰"
                    Accessible.name: qsTranslate("Main", "Drag to reorder %1").arg(quickActionRow.modelData)
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    MouseArea {
                        objectName: "quickActionDrag-" + quickActionRow.modelData
                        anchors.fill: parent
                        preventStealing: true
                        property real pressY: 0
                        onPressed: mouse => pressY = mapToItem(quickSettings.contentItem, mouse.x, mouse.y).y
                        onReleased: mouse => {
                            const delta = mapToItem(quickSettings.contentItem, mouse.x, mouse.y).y - pressY
                            const step = quickActionRow.height + quickActionRow.parent.spacing
                            const target = quickActionRow.index + Math.round(delta / step)
                            quickSettings.profiles.moveQuickActionTo(quickActionRow.modelData, target)
                        }
                    }
                }
                QQC.ToolButton {
                    objectName: "quickActionUp-" + parent.modelData
                    text: "↑"
                    enabled: parent.index > 0
                    onClicked: quickSettings.profiles.moveQuickAction(parent.modelData, -1)
                }
                QQC.ToolButton {
                    objectName: "quickActionDown-" + parent.modelData
                    text: "↓"
                    enabled: parent.index + 1 < quickSettings.profiles.quickActions.length
                    onClicked: quickSettings.profiles.moveQuickAction(parent.modelData, 1)
                }
                QQC.ToolButton {
                    objectName: "quickActionRemove-" + parent.modelData
                    text: "×"
                    Accessible.name: qsTranslate("Main", "Remove %1").arg(quickSettings.quickActionName(parent.modelData))
                    onClicked: quickSettings.profiles.removeQuickAction(parent.modelData)
                }
            }
        }
        Repeater {
            model: ["nav.directions", "nav.destination.replace", "nav.destination.add", "nav.intermediate.add",
                    "navDirectionsFrom", "navReplaceDestination", "navAddDestination", "navAddFirstIntermediate"]
            delegate: QQC.CheckBox {
                required property string modelData
                objectName: "quickActionManual-" + modelData
                visible: quickSettings.profiles.quickActions.includes(modelData)
                text: qsTranslate("Main", "%1: select location manually").arg(quickSettings.quickActionName(modelData))
                checked: {
                    quickSettings.profiles.quickActions
                    return quickSettings.profiles.navigationQuickActionManual(modelData)
                }
                onToggled: quickSettings.profiles.setNavigationQuickActionManual(modelData, checked)
            }
        }
        QQC.CheckBox {
            objectName: "quickActionConfirmNavigationStop"
            visible: quickSettings.profiles.quickActions.includes("nav.startstop")
                     || quickSettings.profiles.quickActions.includes("navigationStartStop")
            text: qsTranslate("Main", "Confirm before stopping navigation")
            checked: {
                quickSettings.profiles.quickActions
                return quickSettings.profiles.navigationQuickActionConfirmStop()
            }
            onToggled: quickSettings.profiles.setNavigationQuickActionConfirmStop(checked)
        }
        ColumnLayout {
            visible: quickSettings.profiles.quickActions.includes("location.simulation")
            QQC.Label { text: qsTranslate("Main", "Location simulation"); font.bold: true }
            QQC.CheckBox {
                objectName: "quickActionSimulationSelected"
                text: qsTranslate("Main", "Use selected track")
                checked: {
                    quickSettings.profiles.quickActions
                    return quickSettings.profiles.gpxSimulationQuickAction().selected
                }
                onToggled: {
                    const options = quickSettings.profiles.gpxSimulationQuickAction()
                    options.selected = checked
                    quickSettings.profiles.setGpxSimulationQuickAction(options)
                }
            }
            QQC.Button {
                objectName: "quickActionSimulationChooseTrack"
                text: qsTranslate("Main", "Choose GPX track")
                onClicked: quickSettings.chooseSimulationTrackRequested()
            }
            QQC.Button {
                objectName: "quickActionSimulationCurrentRecording"
                text: qsTranslate("Main", "Use current recording")
                onClicked: {
                    const options = quickSettings.profiles.gpxSimulationQuickAction()
                    options.file = ""
                    options.current = true
                    options.selected = true
                    quickSettings.profiles.setGpxSimulationQuickAction(options)
                }
            }
            QQC.Label {
                text: {
                    quickSettings.profiles.quickActions
                    const options = quickSettings.profiles.gpxSimulationQuickAction()
                    return options.current ? qsTranslate("Main", "Current recording") : options.file
                }
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            QQC.Label { text: qsTranslate("Main", "Speed multiplier") }
            QQC.SpinBox {
                objectName: "quickActionSimulationSpeed"
                from: 2; to: 16; stepSize: 1
                value: {
                    quickSettings.profiles.quickActions
                    return Math.round(quickSettings.profiles.gpxSimulationQuickAction().speedup * 2)
                }
                textFromValue: value => (value / 2).toFixed(1) + "×"
                valueFromText: text => Math.round(parseFloat(text) * 2)
                onValueModified: {
                    const options = quickSettings.profiles.gpxSimulationQuickAction()
                    options.speedup = value / 2
                    quickSettings.profiles.setGpxSimulationQuickAction(options)
                }
            }
            QQC.Label { text: qsTranslate("Main", "Skip distance (m)") }
            QQC.SpinBox {
                objectName: "quickActionSimulationCutoff"
                from: 0; to: 1000000; stepSize: 10; editable: true
                value: {
                    quickSettings.profiles.quickActions
                    return quickSettings.profiles.gpxSimulationQuickAction().cutoff
                }
                onValueModified: {
                    const options = quickSettings.profiles.gpxSimulationQuickAction()
                    options.cutoff = value
                    quickSettings.profiles.setGpxSimulationQuickAction(options)
                }
            }
        }
        Repeater {
            model: ["orientation", "mapstyle.change", "mapsource.change", "mapoverlay.change", "mapunderlay.change"]
            delegate: ColumnLayout {
                id: mapActionSettings
                required property string modelData
                visible: quickSettings.profiles.quickActions.includes(modelData)
                QQC.Label {
                    text: qsTranslate("Main", "%1 choices").arg(quickSettings.quickActionName(mapActionSettings.modelData))
                    font.bold: true
                }
                QQC.CheckBox {
                    visible: mapActionSettings.modelData !== "orientation"
                    text: qsTranslate("Main", "Show selection dialog")
                    objectName: "quickActionShowDialog-" + mapActionSettings.modelData
                    checked: {
                        quickSettings.profiles.quickActions
                        return quickSettings.profiles.mapQuickActionShowsDialog(mapActionSettings.modelData)
                    }
                    onToggled: quickSettings.profiles.setMapQuickActionShowsDialog(mapActionSettings.modelData, checked)
                }
                Repeater {
                    model: {
                        quickSettings.profiles.quickActions
                        return quickSettings.profiles.mapQuickActionChoices(mapActionSettings.modelData)
                    }
                    delegate: RowLayout {
                        id: selectedMapActionOption
                        required property string modelData
                        required property int index

                        function moveBy(offset: int): void {
                            const actionId = mapActionSettings.modelData
                            const choices = quickSettings.profiles.mapQuickActionChoices(actionId)
                            const target = index + offset
                            const value = choices[index]
                            choices[index] = choices[target]
                            choices[target] = value
                            quickSettings.profiles.setMapQuickActionChoices(actionId, choices)
                        }

                        QQC.Label {
                            Layout.fillWidth: true
                            text: {
                                const option = quickSettings.mapActionOptions(mapActionSettings.modelData)
                                        .find(item => item.id === selectedMapActionOption.modelData)
                                return option ? option.name : selectedMapActionOption.modelData + qsTranslate("Main", " (unavailable)")
                            }
                        }
                        QQC.ToolButton {
                            objectName: "quickActionOptionUp-" + mapActionSettings.modelData + "-" + selectedMapActionOption.modelData
                            text: "↑"
                            enabled: selectedMapActionOption.index > 0
                            onClicked: selectedMapActionOption.moveBy(-1)
                        }
                        QQC.ToolButton {
                            objectName: "quickActionOptionDown-" + mapActionSettings.modelData + "-" + selectedMapActionOption.modelData
                            text: "↓"
                            enabled: selectedMapActionOption.index + 1 < quickSettings.profiles.mapQuickActionChoices(mapActionSettings.modelData).length
                            onClicked: selectedMapActionOption.moveBy(1)
                        }
                    }
                }
                Repeater {
                    model: {
                        quickSettings.profiles.quickActions
                        const id = mapActionSettings.modelData
                        const options = quickSettings.mapActionOptions(id)
                        if (id !== "mapstyle.change")
                            return options
                        const skiEnabled = quickSettings.plugins?.activeIds.includes("skimaps.plugin") ?? false
                        const saved = quickSettings.profiles.mapQuickActionChoices(id)
                        return options.filter(option => saved.includes(option.id)
                            || (option.available && (option.id !== "skimap" || skiEnabled)))
                    }
                    delegate: QQC.CheckBox {
                        required property var modelData
                        objectName: "quickActionOption-" + mapActionSettings.modelData + "-" + modelData.id
                        text: modelData.name + (modelData.available ? "" : qsTranslate("Main", " (unavailable)"))
                        enabled: modelData.available || checked
                        checked: {
                            quickSettings.profiles.quickActions
                            return quickSettings.profiles.mapQuickActionChoices(mapActionSettings.modelData).includes(modelData.id)
                        }
                        onToggled: quickSettings.updateMapQuickActionChoice(
                                       mapActionSettings.modelData, modelData.id, checked)
                    }
                }
            }
        }
        ColumnLayout {
            visible: quickSettings.profiles.quickActions.includes("tracks.showhide") && quickSettings.tracks !== null
            QQC.Label {
                text: qsTranslate("Main", "Selected tracks (leave empty to choose each time)")
                font.bold: true
            }
            QQC.CheckBox {
                objectName: "quickActionTracksAsk"
                text: qsTranslate("Main", "Choose tracks every time")
                checked: {
                    quickSettings.profiles.quickActions
                    return quickSettings.profiles.savedQuickActionOptions("tracks.showhide").ask ?? false
                }
                onClicked: quickSettings.profiles.setSavedQuickActionOptions("tracks.showhide", { ask: checked })
            }
            Repeater {
                model: quickSettings.tracks
                delegate: QQC.CheckBox {
                    required property string fileName
                    required property string name
                    objectName: "quickActionTrack-" + fileName
                    text: fileName.includes("/") ? fileName : name
                    checked: {
                        quickSettings.profiles.quickActions
                        return quickSettings.profiles.mapQuickActionChoices("tracks.showhide").includes(fileName)
                    }
                    onClicked: quickSettings.updateMapQuickActionChoice("tracks.showhide", fileName, checked)
                }
            }
            QQC.CheckBox {
                objectName: "quickActionTrack-currentRecording"
                visible: quickSettings.recorder !== null
                text: qsTranslate("Main", "Current track recording")
                checked: {
                    quickSettings.profiles.quickActions
                    return quickSettings.profiles.mapQuickActionChoices("tracks.showhide").includes("@current-recording")
                }
                onClicked: quickSettings.updateMapQuickActionChoice(
                               "tracks.showhide", "@current-recording", checked)
            }
        }
        Repeater {
            model: ["add.favorite", "add.marker", "gpx.add"]
            delegate: ColumnLayout {
                id: savedActionSettings
                required property string modelData
                visible: quickSettings.profiles.quickActions.includes(modelData)
                function options() { return quickSettings.profiles.savedQuickActionOptions(modelData) }
                function setOption(key, value) {
                    const values = options()
                    values[key] = value
                    quickSettings.profiles.setSavedQuickActionOptions(modelData, values)
                }
                QQC.Label {
                    text: qsTranslate("Main", "%1 settings").arg(quickSettings.quickActionName(savedActionSettings.modelData))
                    font.bold: true
                }
                QQC.CheckBox {
                    objectName: "quickActionManualLocation-" + savedActionSettings.modelData
                    text: qsTranslate("Main", "Choose location on map")
                    checked: {
                        quickSettings.profiles.quickActions
                        return savedActionSettings.options().manual ?? true
                    }
                    onClicked: savedActionSettings.setOption("manual", checked)
                }
                QQC.CheckBox {
                    objectName: "quickActionSavedAutomatic-" + savedActionSettings.modelData
                    visible: savedActionSettings.modelData !== "add.marker"
                    text: savedActionSettings.modelData === "gpx.add" ? qsTranslate("Main", "Use predefined waypoint") : qsTranslate("Main", "Show editor")
                    checked: {
                        quickSettings.profiles.quickActions
                        return savedActionSettings.modelData === "gpx.add"
                            ? (savedActionSettings.options().predefined ?? false)
                            : (savedActionSettings.options().dialog ?? true)
                    }
                    onClicked: savedActionSettings.setOption(savedActionSettings.modelData === "gpx.add" ? "predefined" : "dialog", checked)
                }
                Repeater {
                    model: savedActionSettings.modelData === "gpx.add"
                           ? [{key: "name", label: qsTranslate("Main", "Name")}, {key: "category", label: qsTranslate("Main", "Group")},
                              {key: "description", label: qsTranslate("Main", "Description")}, {key: "address", label: qsTranslate("Main", "Address")},
                              {key: "color", label: qsTranslate("Main", "Color")}, {key: "icon", label: qsTranslate("Main", "Icon")},
                              {key: "background", label: qsTranslate("Main", "Shape")}]
                           : savedActionSettings.modelData === "add.favorite"
                             ? [{key: "name", label: qsTranslate("Main", "Name")}, {key: "category", label: qsTranslate("Main", "Group")},
                                {key: "color", label: qsTranslate("Main", "Color")}] : []
                    delegate: QQC.TextField {
                        required property var modelData
                        objectName: "quickActionSavedField-" + savedActionSettings.modelData + "-" + modelData.key
                        Layout.fillWidth: true
                        placeholderText: modelData.label
                        Accessible.name: placeholderText
                        text: {
                            quickSettings.profiles.quickActions
                            return savedActionSettings.options()[modelData.key] ?? ""
                        }
                        onEditingFinished: savedActionSettings.setOption(modelData.key, text)
                    }
                }
                QQC.ComboBox {
                    objectName: "quickActionWaypointTrack"
                    visible: savedActionSettings.modelData === "gpx.add"
                    Layout.fillWidth: true
                    model: [{ name: qsTranslate("Main", "Choose track each time"), file: "" }].concat(
                               quickSettings.recorder ? [{ name: qsTranslate("Main", "Current track recording"), file: "@current-recording" }] : []).concat(
                               quickSettings.tracks ? Array.from({length: quickSettings.tracks.count}, (_, i) =>
                                   ({ name: quickSettings.tracks.fileName(i), file: quickSettings.tracks.fileName(i) })) : [])
                    textRole: "name"
                    valueRole: "file"
                    currentIndex: {
                        quickSettings.profiles.quickActions
                        return Math.max(0, indexOfValue(savedActionSettings.options().track ?? ""))
                    }
                    onActivated: savedActionSettings.setOption("track", currentValue)
                }
            }
        }
        QQC.Label {
            id: addActionLabel
            text: qsTranslate("Main", "Add action")
        }
        Repeater {
            model: quickSettings.quickActionChoices
            delegate: QQC.Button {
                id: actionButton
                required property var modelData
                property real anchorY: 0
                property real anchorContentY: 0
                objectName: "quickActionAdd-" + modelData.id
                text: modelData.name
                enabled: !quickSettings.profiles.quickActions.includes(modelData.id)
                onClicked: {
                    const viewport = quickSettings.flickable
                    anchorY = mapToItem(viewport.contentItem, 0, 0).y
                    anchorContentY = viewport.contentY
                    quickSettings.pendingActionAnchor = actionButton
                    quickSettings.profiles.addQuickAction(modelData.id)
                }
                onYChanged: {
                    if (quickSettings.pendingActionAnchor === actionButton)
                        quickSettings.settleActionAnchor()
                }
                Component.onDestruction: {
                    if (quickSettings.pendingActionAnchor === actionButton)
                        quickSettings.pendingActionAnchor = null
                }
            }
        }
    }
}
