pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "FocusVisibility.js" as FocusVisibility

QQC.Popup {
    id: distanceSheet
    objectName: "profileDistanceSheet"
    parent: QQC.Overlay.overlay
    x: 0
    y: parent.height - height
    width: parent.width
    height: Math.min(implicitHeight, parent.height)
    modal: true
    focus: true
    padding: 0
    closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    background: Rectangle { color: Kirigami.Theme.backgroundColor }

    readonly property var distanceUnits: [
        {name: qsTranslate("ProfilesPage", "Kilometers and meters"), unit: UnitFormatter.KilometersMeters},
        {name: qsTranslate("ProfilesPage", "Miles and feet"), unit: UnitFormatter.MilesFeet},
        {name: qsTranslate("ProfilesPage", "Miles and meters"), unit: UnitFormatter.MilesMeters},
        {name: qsTranslate("ProfilesPage", "Miles and yards"), unit: UnitFormatter.MilesYards},
        {name: qsTranslate("ProfilesPage", "Nautical miles and meters"), unit: UnitFormatter.NauticalMeters},
        {name: qsTranslate("ProfilesPage", "Nautical miles and feet"), unit: UnitFormatter.NauticalFeet}
    ]
    readonly property var speedUnits: [
        {name: qsTranslate("ProfilesPage", "Kilometers per hour"), unit: UnitFormatter.KilometersPerHour},
        {name: qsTranslate("ProfilesPage", "Miles per hour"), unit: UnitFormatter.MilesPerHour},
        {name: qsTranslate("ProfilesPage", "Meters per second"), unit: UnitFormatter.MetersPerSecond},
        {name: qsTranslate("ProfilesPage", "Minutes per mile"), unit: UnitFormatter.MinutesPerMile},
        {name: qsTranslate("ProfilesPage", "Minutes per kilometer"), unit: UnitFormatter.MinutesPerKilometer},
        {name: qsTranslate("ProfilesPage", "Knots"), unit: UnitFormatter.Knots}
    ]
    readonly property var altitudeUnits: [
        {name: qsTranslate("ProfilesPage", "Meters"), unit: UnitFormatter.Meters},
        {name: qsTranslate("ProfilesPage", "Feet"), unit: UnitFormatter.Feet}
    ]
    readonly property var angleUnits: [
        {name: qsTranslate("ProfilesPage", "Degrees"), unit: UnitFormatter.SignedDegrees},
        {name: qsTranslate("ProfilesPage", "Degrees (0–360°)"), unit: UnitFormatter.CompassDegrees},
        {name: qsTranslate("ProfilesPage", "Mils"), unit: UnitFormatter.Mils}
    ]

    component UnitSheetButton: QQC.Button {
        id: button
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        implicitHeight: Math.max(36, implicitContentHeight + topPadding + bottomPadding)
        contentItem: QQC.Label {
            text: button.text
            color: button.highlighted ? distanceSheet.applyTextColor : distanceSheet.actionColor
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
        background: Rectangle {
            radius: 4
            color: button.highlighted ? distanceSheet.actionColor : distanceSheet.secondaryButtonColor
            opacity: button.down ? 0.8 : 1
            border.width: button.visualFocus ? 2 : 0
            border.color: button.highlighted ? distanceSheet.applyTextColor : distanceSheet.actionColor
        }
    }
    property int initialUnit: 0
    property string scopeName: ""
    property int selectedUnit: initialUnit
    readonly property bool darkSurface: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color actionColor: darkSurface ? "#e09a38" : "#965900"
    readonly property color applyTextColor: darkSurface ? "#181818" : "#ffffff"
    readonly property color secondaryButtonColor: darkSurface ? "#303435" : "#e5e5e5"
    required property color selectionColor
    required property var unitRow
    readonly property string kind: unitRow.kind
    readonly property string unitTitle: unitRow.title
    readonly property string description: unitRow.description
    readonly property var options: unitRow.options
    signal unitApplied(string kind, int unit)

    function openFor(row) {
        unitRow = row
        open()
    }
    onAboutToShow: selectedUnit = unitRow.currentUnit
    contentItem: ColumnLayout {
        spacing: 0

        QQC.Label {
            text: distanceSheet.scopeName.length
                ? qsTr("%1 — %2").arg(distanceSheet.scopeName).arg(distanceSheet.unitTitle)
                : distanceSheet.unitTitle
            font.bold: true
            font.pixelSize: 16
            Accessible.role: Accessible.Heading
            Layout.fillWidth: true
            Layout.margins: 16
        }
        QQC.ScrollView {
            id: unitScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: choices.implicitHeight
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: choices
                width: parent.width
                spacing: 0
                QQC.Label {
                    objectName: "profileUnitDescription"
                    text: distanceSheet.description
                    visible: text.length > 0
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 8
                }
                Repeater {
                    model: distanceSheet.options
                    QQC.RadioDelegate {
                        id: choice
                        required property var modelData
                        objectName: "profile" + distanceSheet.kind + "Choice-" + modelData.unit
                        activeFocusOnTab: true
                        text: modelData.name
                        Accessible.name: text
                        checked: distanceSheet.selectedUnit === modelData.unit
                        Layout.fillWidth: true
                        leftPadding: mirrored ? 16 : 22
                        rightPadding: mirrored ? 22 : 16
                        implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
                        background: Rectangle {
                            color: choice.down || choice.visualFocus
                                ? Qt.alpha(distanceSheet.selectionColor, 0.18) : "transparent"
                        }
                        contentItem: QQC.Label {
                            text: choice.text
                            font.pixelSize: 16
                            wrapMode: Text.Wrap
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: choice.mirrored ? 0 : 50
                            rightPadding: choice.mirrored ? 50 : 0
                        }
                        indicator: Rectangle {
                            x: choice.mirrored ? choice.width - width - choice.rightPadding : choice.leftPadding
                            y: (choice.height - height) / 2
                            implicitWidth: 20
                            implicitHeight: 20
                            radius: width / 2
                            color: "transparent"
                            border.width: 2
                            border.color: choice.checked ? distanceSheet.selectionColor
                                : Qt.alpha(Kirigami.Theme.textColor, 0.55)
                            Accessible.ignored: true
                            Rectangle {
                                anchors.centerIn: parent
                                width: 10
                                height: width
                                radius: width / 2
                                color: distanceSheet.selectionColor
                                visible: choice.checked
                            }
                        }
                        onClicked: distanceSheet.selectedUnit = modelData.unit
                        onActiveFocusChanged: FocusVisibility.reveal(unitScroll.contentItem, choice)
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            spacing: 16
            UnitSheetButton {
                objectName: "cancelProfileDistance"
                text: qsTranslate("ProfilesPage", "Cancel")
                onClicked: distanceSheet.close()
            }
            UnitSheetButton {
                objectName: "applyProfileDistance"
                text: qsTranslate("ProfilesPage", "Apply")
                highlighted: true
                onClicked: {
                    distanceSheet.unitApplied(distanceSheet.kind, distanceSheet.selectedUnit)
                    distanceSheet.close()
                }
            }
        }
    }
}
