pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "simulationSettingsPage"
    title: qsTr("Simulate navigation")
    required property MapView mapView
    required property int speedUnit
    signal closeRequested

    leftPadding: 0
    rightPadding: 0
    topPadding: 0

    function formattedSpeed(speed: int): string {
        return UnitFormatter.speed(speed / 3.6, speedUnit, true)
    }

    function revealKeyboardFocus(item: Item): void {
        if (!item.activeFocus || (item.focusReason !== Qt.TabFocusReason && item.focusReason !== Qt.BacktabFocusReason))
            return
        const view = page.flickable
        const top = item.mapToItem(view.contentItem, 0, 0).y
        view.contentY = Math.max(view.originY, Math.min(
            view.originY + Math.max(0, view.contentHeight - view.height),
            Math.max(top + item.height - view.height, Math.min(view.contentY, top))))
    }

    actions: Kirigami.Action {
        objectName: "closeSimulationSettings"
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component ModeExplanation: QQC.Label {
        Layout.fillWidth: true
        Layout.leftMargin: Kirigami.Units.largeSpacing * 2
        Layout.rightMargin: Layout.leftMargin
        Layout.bottomMargin: Kirigami.Units.largeSpacing
        opacity: 0.72
        wrapMode: Text.Wrap
    }

    ColumnLayout {
        spacing: 0

        ContrastSwitchDelegate {
            id: simulationSwitch
            objectName: "simulateNavigationOption"
            focusPolicy: Qt.StrongFocus
            Layout.fillWidth: true
            leftPadding: Kirigami.Units.largeSpacing * 2
            rightPadding: leftPadding
            implicitHeight: Kirigami.Units.gridUnit * 3
            text: checked ? qsTr("Enabled") : qsTr("Disabled")
            Accessible.name: page.title
            checked: page.mapView.simulateNavigation
            enabled: !page.mapView.routePlanner.guiding
            onToggled: page.mapView.simulateNavigation = checked
            onActiveFocusChanged: page.revealKeyboardFocus(simulationSwitch)
            background: Rectangle {
                color: parent.checked || parent.visualFocus
                    ? Qt.alpha(page.Kirigami.Theme.highlightColor, parent.down ? 0.24 : 0.14)
                    : page.Kirigami.Theme.backgroundColor
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.largeSpacing
            visible: page.mapView.simulateNavigation
            enabled: !page.mapView.routePlanner.guiding
            spacing: 0

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 3
                padding: Kirigami.Units.largeSpacing * 2
                text: qsTr("Speed mode")
            }

            Repeater {
                model: [
                    { mode: MapView.FastPreview, title: qsTr("Fast preview mode"),
                      description: qsTr("The speed of the simulation will be maximum on straight sections and slow down only at intersections.") },
                    { mode: MapView.FixedSpeed, title: qsTr("Fixed speed"),
                      description: qsTr("The simulation will be performed with constant selected speed.") },
                    { mode: MapView.Realistic, title: qsTr("Realistic simulation"),
                      description: qsTr("On straight road sections, speed will be approximate to the maximum allowed speed.\nAt intersections, the simulation will slow down.\nExtra penalties will be applied on traffic signals, stop signs, etc.") }
                ]

                delegate: ColumnLayout {
                    id: option
                    required property var modelData
                    required property int index
                    readonly property bool selected: page.mapView.simulationMode === modelData.mode
                    readonly property bool fixedSpeed: modelData.mode === MapView.FixedSpeed
                    Layout.fillWidth: true
                    spacing: 0

                    QQC.RadioDelegate {
                        id: choice
                        objectName: "simulationSpeedMode-" + option.index
                        focusPolicy: Qt.StrongFocus
                        Layout.fillWidth: true
                        leftPadding: Kirigami.Units.largeSpacing * 2
                        rightPadding: leftPadding
                        implicitHeight: Kirigami.Units.gridUnit * 2.7
                        autoExclusive: false
                        checked: option.selected
                        text: checked && option.fixedSpeed
                            ? qsTr("%1: %2").arg(option.modelData.title).arg(page.formattedSpeed(page.mapView.simulationSpeed))
                            : option.modelData.title
                        onClicked: {
                            page.mapView.simulationMode = option.modelData.mode
                            checked = Qt.binding(() => option.selected)
                        }
                        onActiveFocusChanged: page.revealKeyboardFocus(choice)
                        Rectangle {
                            parent: choice.indicator
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"
                            border.color: Qt.alpha(page.Kirigami.Theme.textColor, 0.65)
                            visible: choice.enabled && !choice.checked
                                && page.Kirigami.Theme.backgroundColor.hslLightness < 0.5
                            Accessible.ignored: true
                        }
                    }

                    QQC.Slider {
                        id: speed
                        objectName: option.fixedSpeed ? "navigationSimulationSpeed" : ""
                        visible: option.selected && option.fixedSpeed
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing * 2
                        Layout.rightMargin: Layout.leftMargin
                        Accessible.name: qsTr("Fixed speed")
                        from: page.mapView.minimumSimulationSpeed
                        to: page.mapView.maximumSimulationSpeed
                        stepSize: 1
                        value: page.mapView.simulationSpeed
                        onMoved: page.mapView.simulationSpeed = value
                        onActiveFocusChanged: page.revealKeyboardFocus(speed)
                    }

                    RowLayout {
                        visible: speed.visible
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing * 2
                        Layout.rightMargin: Layout.leftMargin
                        Layout.bottomMargin: Kirigami.Units.largeSpacing
                        QQC.Label {
                            Layout.fillWidth: true
                            text: page.formattedSpeed(speed.from)
                        }
                        QQC.Label { text: page.formattedSpeed(speed.to) }
                    }

                    ModeExplanation {
                        visible: option.selected
                        text: option.modelData.description
                    }

                    Kirigami.Separator {
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing * 2
                    }
                }
            }
        }
    }
}
