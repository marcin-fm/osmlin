pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: optionsPage
    required property var mapView
    required property var routePlaces
    required property bool locationAvailable
    required property bool compactLayout
    signal closeRequested()
    signal routePlacesRequested()
    signal avoidedRoadsRequested()
    objectName: "routeOptionsPage"
    title: qsTranslate("Main", "Route options")
    property string initialSection: ""
    readonly property var calculationNames: [qsTranslate("Main", "Auto (Fastest available)"),
                                               qsTranslate("Main", "Standard only"), qsTranslate("Main", "Fast only")]
    readonly property var calculationDescriptions: [
        qsTranslate("Main", "Tries to use fast routing. Automatically switches to standard calculation if map dates don't match."),
        qsTranslate("Main", "Always uses standard routing. Slower, but allows navigating with maps from different dates."),
        qsTranslate("Main", "Always uses fast routing. If calculation fails, update your maps or choose Automatic.")
    ]
    onVisibleChanged: scheduleInitialSection()
    onInitialSectionChanged: scheduleInitialSection()

    function scheduleInitialSection() {
        if (!visible || initialSection !== "voice")
            return
        Qt.callLater(() => {
            if (!visible || initialSection !== "voice")
                return
            routeOptionsList.forceLayout()
            const header = routeOptionsList.headerItem
            if (!header || routeOptionsList.height <= 0 || header.voiceRow.height <= 0)
                return
            const offset = header.voiceRow.mapToItem(routeOptionsList.contentItem, 0, 0).y
            routeOptionsList.contentY = offset
            routeOptionsList.returnToBounds()
            initialSection = ""
        })
    }
    actions: Kirigami.Action {
        objectName: "closeRouteOptions"
        text: qsTranslate("Main", "Back to map")
        icon.name: "go-previous"
        onTriggered: optionsPage.closeRequested()
    }

    QQC.Popup {
        id: calculationSheet
        objectName: "routeCalculationMethodSheet"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        modal: true
        focus: true
        padding: 0
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        background: Rectangle { color: Kirigami.Theme.backgroundColor }
        contentItem: QQC.ScrollView {
            objectName: "routeCalculationMethodScroll"
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 0
                QQC.Label {
                    text: qsTranslate("Main", "Route calculation method")
                    font.bold: true
                    Accessible.role: Accessible.Heading
                    Layout.fillWidth: true
                    Layout.margins: 16
                }
                Repeater {
                    model: optionsPage.calculationNames
                    QQC.RadioDelegate {
                        id: methodChoice
                        required property int index
                        required property string modelData
                        objectName: "routeCalculationSheetChoice-" + index
                        text: modelData
                        checked: optionsPage.mapView.routePlanner.calculationMethod === index
                        Layout.fillWidth: true
                        implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
                        contentItem: RowLayout {
                            spacing: methodChoice.spacing
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: Kirigami.Units.smallSpacing
                                QQC.Label {
                                    text: methodChoice.text
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                }
                                QQC.Label {
                                    objectName: "routeCalculationSheetDescription-" + methodChoice.index
                                    text: optionsPage.calculationDescriptions[methodChoice.index]
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    opacity: 0.7
                                }
                            }
                            Item { Layout.preferredWidth: methodChoice.indicator.width }
                        }
                        onClicked: {
                            optionsPage.mapView.routePlanner.calculationMethod = index
                            calculationSheet.close()
                        }
                    }
                }
                QQC.Button {
                    objectName: "closeRouteCalculationSheet"
                    text: qsTranslate("Main", "Close")
                    Layout.alignment: Qt.AlignRight
                    Layout.margins: 16
                    onClicked: calculationSheet.close()
                }
            }
        }
    }

    ListView {
        id: routeOptionsList
        onHeightChanged: optionsPage.scheduleInitialSection()
        onMovementStarted: optionsPage.initialSection = ""
        model: optionsPage.mapView.routePlanner.routingOptions
        header: ColumnLayout {
            property alias voiceRow: guidancePreferences.voiceRow
            width: optionsPage.availableWidth
            spacing: 0
            OnlineRoutingControls {
                planner: optionsPage.mapView.routePlanner
                Layout.fillWidth: true
            }
            QQC.ItemDelegate {
                objectName: "showAlongRoute"
                Layout.fillWidth: true
                visible: optionsPage.routePlaces !== null
                enabled: optionsPage.mapView.routePlanner.state === RoutePlanner.Ready && !optionsPage.mapView.routePlanner.publicTransport
                text: qsTranslate("Main", "Show along the route")
                onClicked: optionsPage.routePlacesRequested()
            }
            QQC.SwitchDelegate {
                objectName: "simulateNavigationOption"
                Layout.fillWidth: true
                enabled: optionsPage.locationAvailable && !optionsPage.mapView.routePlanner.guiding
                text: qsTranslate("Main", "Simulate navigation")
                checked: optionsPage.mapView.simulateNavigation
                onToggled: optionsPage.mapView.simulateNavigation = checked
            }
            QQC.ComboBox {
                objectName: "navigationSimulationMode"
                Layout.fillWidth: true
                visible: optionsPage.mapView.simulateNavigation
                enabled: !optionsPage.mapView.routePlanner.guiding
                Accessible.name: qsTranslate("Main", "Simulation mode")
                textRole: "label"
                valueRole: "mode"
                model: [
                    { label: qsTranslate("Main", "Fast preview"), mode: MapView.FastPreview },
                    { label: qsTranslate("Main", "Fixed speed"), mode: MapView.FixedSpeed },
                    { label: qsTranslate("Main", "Realistic"), mode: MapView.Realistic }
                ]
                currentValue: optionsPage.mapView.simulationMode
                onActivated: optionsPage.mapView.simulationMode = currentValue
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    required property int index
                    objectName: "navigationSimulationMode-" + index
                    width: ListView.view.width
                    text: modelData.label
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: optionsPage.mapView.simulateNavigation && optionsPage.mapView.simulationMode === MapView.FixedSpeed
                enabled: !optionsPage.mapView.routePlanner.guiding
                QQC.Label {
                    text: qsTranslate("Main", "Speed (km/h)")
                }
                QQC.SpinBox {
                    objectName: "navigationSimulationSpeed"
                    Layout.fillWidth: true
                    Accessible.name: qsTranslate("Main", "Speed (km/h)")
                    from: optionsPage.mapView.minimumSimulationSpeed
                    to: optionsPage.mapView.maximumSimulationSpeed
                    editable: true
                    value: optionsPage.mapView.simulationSpeed
                    onValueModified: optionsPage.mapView.simulationSpeed = value
                }
            }
            QQC.ItemDelegate {
                objectName: "avoidedRoadsOption"
                Layout.fillWidth: true
                visible: optionsPage.mapView.routePlanner.usesOfflineRouter
                text: qsTranslate("Main", "Avoided roads (%1)").arg(optionsPage.mapView.routePlanner.avoidedRoads.length)
                onClicked: optionsPage.avoidedRoadsRequested()
            }
            QQC.SwitchDelegate {
                objectName: "alwaysShowSpeedLimitOption"
                Layout.fillWidth: true
                visible: optionsPage.mapView.routePlanner.usesOfflineRouter
                text: qsTranslate("Main", "Always show speed limit")
                checked: optionsPage.mapView.routePlanner.alwaysShowSpeedLimit
                onToggled: optionsPage.mapView.routePlanner.alwaysShowSpeedLimit = checked
            }
            QQC.SwitchDelegate {
                objectName: "temporaryLimitationsOption"
                Layout.fillWidth: true
                visible: optionsPage.mapView.routePlanner.usesOfflineRouter
                enabled: !optionsPage.mapView.routePlanner.guiding && !optionsPage.mapView.routePlanner.guidancePaused
                text: qsTranslate("Main", "Consider temporary limitations")
                checked: optionsPage.mapView.routePlanner.considerTemporaryLimitations
                onToggled: optionsPage.mapView.routePlanner.considerTemporaryLimitations = checked
            }
            RowLayout {
                Layout.fillWidth: true
                visible: optionsPage.mapView.routePlanner.supportsFastRouting && !optionsPage.compactLayout
                spacing: Kirigami.Units.smallSpacing

                QQC.Label {
                    Layout.fillWidth: true
                    leftPadding: Kirigami.Units.smallSpacing
                    text: qsTranslate("Main", "Route calculation method")
                    wrapMode: Text.Wrap
                }
                QQC.ComboBox {
                    objectName: "routeCalculationMethod"
                    Layout.preferredWidth: optionsPage.availableWidth / 2
                    enabled: !optionsPage.mapView.routePlanner.guiding && !optionsPage.mapView.routePlanner.guidancePaused
                    model: optionsPage.calculationNames
                    currentIndex: optionsPage.mapView.routePlanner.calculationMethod
                    Accessible.name: qsTranslate("Main", "Route calculation method")
                    delegate: QQC.ItemDelegate {
                        required property int index
                        required property string modelData
                        objectName: "routeCalculationMethod-" + index
                        width: ListView.view.width
                        text: modelData
                    }
                    onActivated: index => optionsPage.mapView.routePlanner.calculationMethod = index
                }
            }
            QQC.ItemDelegate {
                objectName: "routeCalculationMethodMobile"
                Layout.fillWidth: true
                visible: optionsPage.mapView.routePlanner.supportsFastRouting && optionsPage.compactLayout
                enabled: !optionsPage.mapView.routePlanner.guiding && !optionsPage.mapView.routePlanner.guidancePaused
                Accessible.name: qsTranslate("Main", "Route calculation method: %1").arg(optionsPage.calculationNames[optionsPage.mapView.routePlanner.calculationMethod])
                contentItem: ColumnLayout {
                    QQC.Label { text: qsTranslate("Main", "Route calculation method"); Layout.fillWidth: true; wrapMode: Text.Wrap }
                    QQC.Label {
                        text: optionsPage.calculationNames[optionsPage.mapView.routePlanner.calculationMethod]
                        color: Kirigami.Theme.disabledTextColor
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                    }
                }
                onClicked: calculationSheet.open()
            }
            GuidancePreferences {
                id: guidancePreferences
                planner: optionsPage.mapView.routePlanner
                routePlaces: optionsPage.routePlaces
                availableWidth: optionsPage.availableWidth
                Layout.fillWidth: true
            }
        }
        delegate: Loader {
            id: control
            required property var modelData
            width: optionsPage.availableWidth
            enabled: !optionsPage.mapView.routePlanner.guiding && !optionsPage.mapView.routePlanner.guidancePaused
            sourceComponent: modelData.kind === "switch" ? switchControl
                : modelData.kind === "choice" ? choiceControl : dimensionControl

            Component {
                id: switchControl
                QQC.SwitchDelegate {
                    objectName: "routingSwitch-" + control.modelData.id
                    text: control.modelData.name
                    checked: control.modelData.enabled
                    onToggled: optionsPage.mapView.routePlanner.setRoutingSwitch(control.modelData.id, checked)
                }
            }

            Component {
                id: choiceControl
                RowLayout {
                    spacing: Kirigami.Units.smallSpacing
                    QQC.Label {
                        Layout.fillWidth: true
                        leftPadding: Kirigami.Units.smallSpacing
                        text: control.modelData.name
                        wrapMode: Text.Wrap
                    }
                    QQC.ComboBox {
                        objectName: "routingChoice-" + control.modelData.id
                        Layout.preferredWidth: control.width / 2
                        model: control.modelData.choices
                        delegate: QQC.ItemDelegate {
                            required property var modelData
                            objectName: "routingChoiceValue-" + modelData.id
                            width: ListView.view.width
                            text: modelData.name
                        }
                        textRole: "name"
                        currentIndex: control.modelData.current
                        Accessible.name: control.modelData.name
                        onActivated: index => optionsPage.mapView.routePlanner.setRoutingChoice(control.modelData.id, model[index].id)
                    }
                }
            }

            Component {
                id: dimensionControl
                QQC.ItemDelegate {
                    objectName: "routingDimension-" + control.modelData.id
                    text: control.modelData.value > 0
                        ? qsTranslate("Main", "%1: %2 %3").arg(control.modelData.name)
                            .arg(Number(control.modelData.value).toLocaleString(Qt.locale()))
                            .arg(control.modelData.unit)
                        : qsTranslate("Main", "%1: None").arg(control.modelData.name)
                    onClicked: {
                        dimensionDialog.dimension = control.modelData
                        dimensionEdit.text = control.modelData.value > 0
                            ? Number(control.modelData.value).toLocaleString(Qt.locale(), 'f', 3) : ""
                        dimensionDialog.open()
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: dimensionDialog
        objectName: "routingDimensionDialog"
        property var dimension: ({})
        modal: true
        anchors.centerIn: parent
        width: Math.min(optionsPage.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 20)
        title: dimension.name ?? ""
        standardButtons: QQC.Dialog.Save | QQC.Dialog.Cancel
        onOpened: dimensionEdit.forceActiveFocus()
        onAccepted: {
            const value = dimensionEdit.text.trim()
            const previousPosition = routeOptionsList.contentY
            optionsPage.mapView.routePlanner.setRoutingDimension(dimension.id,
                value.length > 0 ? Number.fromLocaleString(Qt.locale(), value) : 0)
            routeOptionsList.forceLayout()
            routeOptionsList.contentY = previousPosition
        }

        RowLayout {
            QQC.TextField {
                id: dimensionEdit
                objectName: "routingDimensionInput"
                Layout.fillWidth: true
                placeholderText: qsTranslate("Main", "None")
                Accessible.name: dimensionDialog.title
                Accessible.description: dimensionDialog.dimension.unit ?? ""
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                validator: DoubleValidator { bottom: 0; decimals: 3; notation: DoubleValidator.StandardNotation }
                onTextChanged: {
                    const save = dimensionDialog.standardButton(QQC.Dialog.Save)
                    if (save)
                        save.enabled = acceptableInput || text.trim().length === 0
                }
                onAccepted: dimensionDialog.accept()
            }
            QQC.Label {
                objectName: "routingDimensionUnit"
                text: dimensionDialog.dimension.unit ?? ""
            }
        }
    }
}
