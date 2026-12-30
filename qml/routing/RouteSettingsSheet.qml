pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: sheet
    objectName: "routeSettingsSheet"

    required property MapView mapView
    required property bool routePlacesAvailable
    required property bool tracksAvailable
    required property bool simulationAvailable
    readonly property RoutePlanner planner: mapView.routePlanner
    readonly property bool blocksMapInput: visible || transportTypes.visible
    readonly property bool canChangeRoute: !planner.guiding && !planner.guidancePaused
    readonly property var privateAccess: planner.routingOptions.find(option =>
        option.id === "allow_private" || option.id === "allow_private_for_truck")
    readonly property var shortRoute: planner.routingOptions.find(option => option.id === "short_way")
    readonly property var transportExclusions: planner.publicTransport
        ? ["avoid_bus", "avoid_ferry", "avoid_tram", "avoid_train", "avoid_share_taxi", "avoid_subway"]
            .map(id => planner.routingOptions.find(option => option.id === id && option.kind === "switch"))
            .filter(option => option !== undefined)
        : []
    signal navigationSettingsRequested(string section)
    signal simulationSettingsRequested
    signal avoidedRoadsRequested
    signal routePlacesRequested
    signal tracksRequested

    parent: QQC.Overlay.overlay
    x: 0
    y: parent.height - height
    width: parent.width
    height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit * 2)
    margins: 0
    padding: 0
    modal: true
    closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    title: qsTr("Settings")
    onOpened: options.contentY = 0

    header: Kirigami.Heading {
        level: 2
        text: sheet.title
        padding: Kirigami.Units.largeSpacing * 2
        color: Kirigami.Theme.highlightColor
    }

    component ActionRow: QQC.ItemDelegate {
        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3
        leftPadding: Kirigami.Units.largeSpacing * 2
        rightPadding: leftPadding
        spacing: Kirigami.Units.gridUnit
        icon.width: Kirigami.Units.iconSizes.smallMedium
        icon.height: Kirigami.Units.iconSizes.smallMedium
    }

    component ToggleRow: ContrastSwitchDelegate {
        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3
        leftPadding: Kirigami.Units.largeSpacing * 2
        rightPadding: leftPadding
        spacing: Kirigami.Units.gridUnit
        icon.width: Kirigami.Units.iconSizes.smallMedium
        icon.height: Kirigami.Units.iconSizes.smallMedium
    }

    component SettingsButton: QQC.ToolButton {
        Layout.preferredWidth: Kirigami.Units.gridUnit * 3
        Layout.fillHeight: true
        icon.name: "configure"
    }

    component SectionDivider: Kirigami.Separator {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        Layout.bottomMargin: Kirigami.Units.smallSpacing
    }

    contentItem: Flickable {
        id: options
        implicitHeight: rows.implicitHeight
        contentWidth: width
        contentHeight: rows.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        QQC.ScrollBar.vertical: QQC.ScrollBar {}
        clip: true

        ColumnLayout {
            id: rows
            width: options.width
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                ToggleRow {
                    id: sound
                    objectName: "routeSheetSound"
                    implicitHeight: Kirigami.Units.gridUnit * 4
                    text: qsTr("Sound")
                    Accessible.description: qsTr("Voice prompts")
                    checked: !sheet.planner.voiceMuted
                    onToggled: sheet.planner.voiceMuted = !checked
                    contentItem: RowLayout {
                        spacing: sound.spacing
                        Kirigami.Icon {
                            source: sound.checked ? "audio-volume-high" : "audio-volume-muted"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.rightMargin: sound.indicator.width + sound.spacing
                            spacing: 0
                            QQC.Label { text: sound.text }
                            QQC.Label {
                                text: sound.Accessible.description
                                color: Kirigami.Theme.disabledTextColor
                            }
                        }
                    }
                }
                Kirigami.Separator { Layout.preferredHeight: Kirigami.Units.gridUnit * 2 }
                SettingsButton {
                    objectName: "routeSheetVoiceSettings"
                    visible: !sheet.planner.publicTransport
                    Accessible.name: qsTr("Voice guidance settings")
                    onClicked: sheet.navigationSettingsRequested("voice")
                }
            }
            SectionDivider {}

            ActionRow {
                objectName: "routeSheetAvoidRoads"
                visible: sheet.planner.usesOfflineRouter && !sheet.planner.publicTransport
                text: qsTr("Avoid roads…")
                icon.name: "dialog-warning"
                onClicked: sheet.avoidedRoadsRequested()
            }
            ActionRow {
                objectName: "routeSheetAvoidTransportTypes"
                visible: sheet.transportExclusions.length > 0
                enabled: sheet.canChangeRoute
                text: qsTr("Avoid transport types…")
                icon.name: "public-transport"
                onClicked: {
                    sheet.close()
                    transportTypes.open()
                }
            }
            ActionRow {
                objectName: "routeSheetShowAlongRoute"
                visible: sheet.routePlacesAvailable && !sheet.planner.publicTransport
                enabled: sheet.planner.state === RoutePlanner.Ready
                text: qsTr("Show along the route")
                icon.name: "find-location"
                onClicked: sheet.routePlacesRequested()
            }
            ActionRow {
                visible: sheet.tracksAvailable && sheet.canChangeRoute && !sheet.planner.publicTransport
                text: qsTr("Follow track")
                icon.name: "document-open"
                onClicked: sheet.tracksRequested()
            }
            SectionDivider { visible: !sheet.planner.publicTransport }

            ToggleRow {
                visible: sheet.privateAccess !== undefined
                enabled: sheet.canChangeRoute
                text: sheet.privateAccess?.name ?? ""
                checked: sheet.privateAccess?.enabled ?? false
                icon.name: "object-locked"
                onToggled: sheet.planner.setRoutingSwitch(sheet.privateAccess.id, checked)
            }
            ToggleRow {
                objectName: "routeSheetShortWay"
                visible: sheet.shortRoute !== undefined
                enabled: sheet.canChangeRoute
                text: sheet.shortRoute?.name ?? ""
                checked: sheet.shortRoute?.enabled ?? false
                icon.name: "route"
                onToggled: sheet.planner.setRoutingSwitch(sheet.shortRoute.id, checked)
            }
            ToggleRow {
                objectName: "routeSheetTemporaryLimitations"
                visible: sheet.planner.usesOfflineRouter
                enabled: sheet.canChangeRoute
                text: qsTr("Consider temporary limitations")
                checked: sheet.planner.considerTemporaryLimitations
                icon.name: "tools-report-bug"
                onToggled: sheet.planner.considerTemporaryLimitations = checked
            }
            SectionDivider {}

            ActionRow {
                objectName: "routeSheetNavigationSettings"
                text: qsTr("Navigation settings")
                icon.name: "configure"
                onClicked: sheet.navigationSettingsRequested("")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                visible: sheet.simulationAvailable && !sheet.planner.publicTransport
                ToggleRow {
                    objectName: "routeSheetSimulateNavigation"
                    enabled: !sheet.planner.guiding
                    text: qsTr("Simulate navigation")
                    checked: sheet.mapView.simulateNavigation
                    icon.name: "go-up"
                    VerticalTouchSwipeGuard { id: simulationSwipe }
                    onToggled: {
                        if (simulationSwipe.swiped) {
                            checked = Qt.binding(() => sheet.mapView.simulateNavigation)
                            return
                        }
                        sheet.mapView.simulateNavigation = checked
                    }
                }
                Kirigami.Separator { Layout.preferredHeight: Kirigami.Units.gridUnit * 2 }
                SettingsButton {
                    objectName: "routeSheetSimulationSettings"
                    Accessible.name: qsTr("Simulation settings")
                    onClicked: sheet.simulationSettingsRequested()
                }
            }
        }
    }

    footer: QQC.Pane {
        padding: Kirigami.Units.largeSpacing * 2

        contentItem: QQC.Button {
            objectName: "closeRouteSettingsSheet"
            text: qsTr("Close")
            onClicked: sheet.close()
        }
    }

    QQC.Dialog {
        id: transportTypes
        objectName: "avoidTransportTypesDialog"
        parent: sheet.parent
        x: 0
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit * 2)
        margins: 0
        padding: 0
        modal: true
        title: qsTr("Avoid transport types…")
        ListModel { id: transportDraft }
        onAboutToShow: {
            transportDraft.clear()
            for (const option of sheet.transportExclusions)
                transportDraft.append({ optionId: option.id, name: option.name, excluded: option.enabled })
        }
        onOpened: {
            exclusions.contentItem.cancelFlick()
            exclusions.contentItem.contentY = exclusions.contentItem.originY
        }
        onAccepted: {
            if (!sheet.canChangeRoute || !sheet.planner.publicTransport)
                return
            for (let i = 0; i < transportDraft.count; ++i) {
                const selection = transportDraft.get(i)
                sheet.planner.setRoutingSwitch(selection.optionId, selection.excluded)
            }
        }

        contentItem: QQC.ScrollView {
            id: exclusions
            objectName: "avoidTransportTypesList"
            implicitHeight: exclusionRows.implicitHeight
            contentHeight: exclusionRows.implicitHeight
            contentWidth: availableWidth
            clip: true
            QQC.ScrollBar.horizontal.policy: QQC.ScrollBar.AlwaysOff

            ColumnLayout {
                id: exclusionRows
                width: exclusions.availableWidth
                spacing: 0

                QQC.Label {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.largeSpacing * 2
                    text: qsTr("Select public transport types to avoid for navigation:")
                    wrapMode: Text.Wrap
                }
                SectionDivider {}
                Repeater {
                    model: transportDraft
                    delegate: ToggleRow {
                        required property int index
                        required property string optionId
                        required property string name
                        required property bool excluded
                        objectName: optionId
                        text: name
                        checked: excluded
                        onToggled: transportDraft.setProperty(index, "excluded", checked)
                    }
                }
            }
        }

        footer: QQC.Pane {
            padding: Kirigami.Units.largeSpacing * 2
            contentItem: RowLayout {
                QQC.Button {
                    objectName: "cancelAvoidTransportTypes"
                    Layout.fillWidth: true
                    text: qsTr("Cancel")
                    onClicked: transportTypes.reject()
                }
                QQC.Button {
                    objectName: "applyAvoidTransportTypes"
                    Layout.fillWidth: true
                    text: qsTr("Apply")
                    highlighted: true
                    enabled: sheet.canChangeRoute && sheet.planner.publicTransport
                    onClicked: transportTypes.accept()
                }
            }
        }
    }
}
