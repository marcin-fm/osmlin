pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "profilesPage"

    required property ApplicationProfiles profiles
    required property MapView mapView
    required property var orientationModes
    property bool compactLayout: false
    readonly property var distanceUnits: [
        {name: qsTr("Kilometers and meters"), unit: UnitFormatter.KilometersMeters},
        {name: qsTr("Miles and feet"), unit: UnitFormatter.MilesFeet},
        {name: qsTr("Miles and meters"), unit: UnitFormatter.MilesMeters},
        {name: qsTr("Miles and yards"), unit: UnitFormatter.MilesYards},
        {name: qsTr("Nautical miles and meters"), unit: UnitFormatter.NauticalMeters},
        {name: qsTr("Nautical miles and feet"), unit: UnitFormatter.NauticalFeet}
    ]
    readonly property var speedUnits: [
        {name: qsTr("Kilometers per hour"), unit: UnitFormatter.KilometersPerHour},
        {name: qsTr("Miles per hour"), unit: UnitFormatter.MilesPerHour},
        {name: qsTr("Meters per second"), unit: UnitFormatter.MetersPerSecond},
        {name: qsTr("Minutes per mile"), unit: UnitFormatter.MinutesPerMile},
        {name: qsTr("Minutes per kilometer"), unit: UnitFormatter.MinutesPerKilometer},
        {name: qsTr("Knots"), unit: UnitFormatter.Knots}
    ]
    readonly property var altitudeUnits: [
        {name: qsTr("Meters"), unit: UnitFormatter.Meters},
        {name: qsTr("Feet"), unit: UnitFormatter.Feet}
    ]
    readonly property var screenWakeDurations: [
        {name: qsTr("Keep screen on"), seconds: 0},
        {name: qsTr("5 seconds"), seconds: 5}, {name: qsTr("10 seconds"), seconds: 10},
        {name: qsTr("15 seconds"), seconds: 15}, {name: qsTr("20 seconds"), seconds: 20},
        {name: qsTr("30 seconds"), seconds: 30}, {name: qsTr("45 seconds"), seconds: 45},
        {name: qsTr("60 seconds"), seconds: 60}
    ]
    signal closeRequested
    signal configureWidgetsRequested
    signal configureQuickActionsRequested
    signal coordinateFormatsRequested
    signal importProfilesRequested
    signal exportProfileRequested
    signal routingOptionsRequested
    signal screenControlRequested(var durations)
    readonly property var activeProfile: profiles.profiles.find(profile => profile.id === profiles.active)

    component ProfileSwitch: ContrastSwitchDelegate {
        Layout.fillWidth: true
    }

    title: qsTr("App profiles")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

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
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        property int selectedUnit: page.profiles.distanceUnit
        property string unitKind: "distance"
        readonly property var options: unitKind === "speed" ? page.speedUnits
            : unitKind === "altitude" ? page.altitudeUnits : page.distanceUnits
        onAboutToShow: selectedUnit = unitKind === "speed" ? page.profiles.speedUnit
            : unitKind === "altitude" ? page.profiles.altitudeUnit : page.profiles.distanceUnit
        contentItem: ColumnLayout {
            QQC.Label {
                text: distanceSheet.unitKind === "speed" ? qsTr("Speed")
                    : distanceSheet.unitKind === "altitude" ? qsTr("Altitude") : qsTr("Length")
                font.bold: true
                Layout.fillWidth: true
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: choices.implicitHeight
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    id: choices
                    width: parent.width
                    spacing: 0
                    Repeater {
                        model: distanceSheet.options
                        QQC.RadioDelegate {
                            required property var modelData
                            objectName: "profile" + (distanceSheet.unitKind === "speed" ? "Speed"
                                : distanceSheet.unitKind === "altitude" ? "Altitude" : "Distance") + "Choice-" + modelData.unit
                            text: modelData.name
                            checked: distanceSheet.selectedUnit === modelData.unit
                            Layout.fillWidth: true
                            contentItem: QQC.Label {
                                text: parent.text
                                wrapMode: Text.Wrap
                                verticalAlignment: Text.AlignVCenter
                                leftPadding: parent.mirrored ? parent.indicator.width + parent.spacing : 0
                                rightPadding: parent.mirrored ? 0 : parent.indicator.width + parent.spacing
                            }
                            onClicked: distanceSheet.selectedUnit = modelData.unit
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Button {
                    objectName: "cancelProfileDistance"
                    text: qsTr("Cancel")
                    Layout.fillWidth: true
                    onClicked: distanceSheet.close()
                }
                QQC.Button {
                    objectName: "applyProfileDistance"
                    text: qsTr("Apply")
                    highlighted: true
                    Layout.fillWidth: true
                    onClicked: {
                        if (distanceSheet.unitKind === "speed")
                            page.profiles.speedUnit = distanceSheet.selectedUnit
                        else if (distanceSheet.unitKind === "altitude")
                            page.profiles.altitudeUnit = distanceSheet.selectedUnit
                        else
                            page.profiles.distanceUnit = distanceSheet.selectedUnit
                        distanceSheet.close()
                    }
                }
            }
        }
    }

    Kirigami.FormLayout {
        RowLayout {
            Kirigami.FormData.label: qsTr("Current profile:")
            Kirigami.Icon {
                objectName: "activeProfileIcon"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
                source: page.activeProfile?.icon ?? ""
                isMask: true
                color: page.activeProfile?.color ?? Kirigami.Theme.textColor
            }
            QQC.ComboBox {
                objectName: "activeApplicationProfile"
                model: page.profiles.profiles.filter(profile => profile.available)
                textRole: "label"
                valueRole: "id"
                currentValue: page.profiles.active
                onActivated: page.profiles.active = currentValue
            }
        }
        QQC.Button {
            objectName: "createApplicationProfile"
            text: qsTr("New profile")
            icon.name: "list-add"
            onClicked: editProfile.begin(false)
        }
        QQC.Button {
            objectName: "renameApplicationProfile"
            text: qsTr("Rename current profile")
            visible: page.activeProfile?.custom ?? false
            onClicked: editProfile.begin(true)
        }
        QQC.Button {
            objectName: "editProfileAppearance"
            text: qsTr("Profile appearance")
            icon.name: "preferences-desktop-color"
            onClicked: appearance.begin()
        }
        QQC.Button {
            objectName: "removeApplicationProfile"
            text: qsTr("Delete current profile")
            visible: page.activeProfile?.custom ?? false
            onClicked: {
                deleteProfile.profileId = page.profiles.active
                deleteProfile.profileName = page.activeProfile.label
                deleteProfile.open()
            }
        }
        ProfileSwitch {
            objectName: "rememberApplicationProfile"
            Kirigami.FormData.label: qsTr("Startup:")
            text: qsTr("Use last profile")
            checked: page.profiles.rememberLast
            onToggled: page.profiles.rememberLast = checked
        }
        QQC.ComboBox {
            objectName: "startupApplicationProfile"
            Kirigami.FormData.label: qsTr("Default profile:")
            enabled: !page.profiles.rememberLast
            model: page.profiles.profiles.filter(profile => profile.available)
            textRole: "label"
            valueRole: "id"
            currentValue: page.profiles.startup
            onActivated: page.profiles.startup = currentValue
        }
        QQC.Button {
            objectName: "configureMapWidgets"
            text: qsTr("Configure map widgets")
            icon.name: "configure"
            onClicked: page.configureWidgetsRequested()
        }
        QQC.Button {
            objectName: "configureQuickActions"
            text: qsTr("Quick actions")
            icon.name: "configure"
            onClicked: page.configureQuickActionsRequested()
        }
        QQC.Button {
            objectName: "profileTransitRoutingOptions"
            visible: page.profiles.routingProfile === "public_transport"
            enabled: !page.mapView.routePlanner.guiding
            text: qsTr("Public transport route options")
            icon.name: "configure"
            onClicked: page.routingOptionsRequested()
        }
        QQC.ComboBox {
objectName: "profileMapOrientation"
Layout.fillWidth: page.compactLayout
            Kirigami.FormData.label: qsTr("Rotate map to:")
            model: page.orientationModes
            textRole: "name"
            valueRole: "mode"
            currentValue: page.mapView.orientation
            onActivated: page.mapView.orientation = currentValue

            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "profileMapOrientation-" + modelData.mode
                width: ListView.view.width
                text: modelData.name
            }
        }
        QQC.ItemDelegate {
            id: screenControlRow
            objectName: "openScreenControl"
            visible: page.compactLayout
            Layout.fillWidth: true
            Layout.minimumHeight: 56
            text: qsTr("Screen control")
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                Kirigami.Icon {
                    source: Qt.resolvedUrl("screen-control.svg")
                    isMask: true
                    color: Kirigami.Theme.textColor
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Layout.preferredWidth
                }
                QQC.Label {
                    text: screenControlRow.text
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                }
            }
            onClicked: page.screenControlRequested(page.screenWakeDurations)
        }
        ProfileSwitch {
            objectName: "systemScreenTimeout"
            visible: !page.compactLayout
            text: qsTr("Use system screen timeout")
            checked: page.profiles.systemScreenTimeout
            onToggled: page.profiles.systemScreenTimeout = checked
        }
        QQC.ComboBox {
            objectName: "screenWakeSeconds"
            visible: !page.compactLayout
            Kirigami.FormData.label: qsTr("Screen timeout after interaction:")
            enabled: !page.profiles.systemScreenTimeout
            textRole: "name"
            valueRole: "seconds"
            model: page.screenWakeDurations
            currentValue: page.profiles.screenWakeSeconds
            onActivated: page.profiles.screenWakeSeconds = currentValue
        }
        ProfileSwitch {
            objectName: "screenWakeInstructions"
            visible: !page.compactLayout
            text: qsTr("Keep screen on for navigation instructions")
            checked: page.profiles.screenWakeInstructions
            onToggled: page.profiles.screenWakeInstructions = checked
        }
        QQC.Label {
            visible: !page.compactLayout
            text: qsTr("Display inhibition depends on the desktop. It cannot wake or unlock a sleeping screen.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        QQC.ComboBox {
            id: distanceUnit
            objectName: "profileDistanceUnit"
            Kirigami.FormData.label: qsTr("Units of length:")
            visible: !page.compactLayout
            FontMetrics {
                id: distanceUnitMetrics
                font: distanceUnit.font
            }
            popup.width: Math.min(page.width, Math.max(distanceUnit.width,
                ...distanceUnit.model.map(option => distanceUnitMetrics.advanceWidth(option.name)
                    + 2 * Kirigami.Units.gridUnit)))
            textRole: "name"
            valueRole: "unit"
            model: page.distanceUnits
            currentValue: page.profiles.distanceUnit
            onActivated: page.profiles.distanceUnit = currentValue
        }
        QQC.ItemDelegate {
            id: distanceMobile
            objectName: "profileDistanceUnitMobile"
            visible: page.compactLayout
            text: page.distanceUnits.find(option => option.unit === page.profiles.distanceUnit)?.name ?? ""
            Accessible.name: qsTr("Length: %1").arg(text)
            Layout.fillWidth: true
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                Kirigami.Icon {
                    source: Qt.resolvedUrl("units-length.svg")
                    isMask: true
                    color: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                    Layout.preferredHeight: Layout.preferredWidth
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    QQC.Label { text: qsTr("Length"); Layout.fillWidth: true }
                    QQC.Label {
                        text: distanceMobile.text
                        opacity: 0.75
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }
            onClicked: { distanceSheet.unitKind = "distance"; distanceSheet.open() }
        }
        QQC.ComboBox {
            id: speedUnit
            objectName: "profileSpeedUnit"
            Kirigami.FormData.label: qsTr("Speed units:")
            visible: !page.compactLayout
            FontMetrics {
                id: speedUnitMetrics
                font: speedUnit.font
            }
            popup.width: Math.min(page.width, Math.max(speedUnit.width,
                ...speedUnit.model.map(option => speedUnitMetrics.advanceWidth(option.name)
                    + 2 * Kirigami.Units.gridUnit)))
            textRole: "name"
            valueRole: "unit"
            model: page.speedUnits
            currentValue: page.profiles.speedUnit
            onActivated: page.profiles.speedUnit = currentValue
        }
        QQC.ComboBox {
            objectName: "profileAltitudeUnit"
            Kirigami.FormData.label: qsTr("Units of altitude:")
            visible: !page.compactLayout
            textRole: "name"
            valueRole: "unit"
            model: page.altitudeUnits
            currentValue: page.profiles.altitudeUnit
            onActivated: page.profiles.altitudeUnit = currentValue
        }
        Repeater {
            model: [
                {kind: "altitude", title: qsTr("Altitude"), icon: "units-altitude.svg",
                    value: page.profiles.altitudeUnit, options: page.altitudeUnits},
                {kind: "speed", title: qsTr("Speed"), icon: "units-speed.svg",
                    value: page.profiles.speedUnit, options: page.speedUnits}
            ]
            QQC.ItemDelegate {
                id: unitMobile
required property var modelData
                objectName: "profile" + (modelData.kind === "speed" ? "Speed" : "Altitude") + "UnitMobile"
                visible: page.compactLayout
                Layout.fillWidth: true
                text: modelData.options.find(option => option.unit === modelData.value)?.name ?? ""
                Accessible.name: qsTr("%1: %2").arg(modelData.title).arg(text)
                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing
                    Kirigami.Icon {
                        source: Qt.resolvedUrl(unitMobile.modelData.icon)
                        isMask: true
                        color: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
                        Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                        Layout.preferredHeight: Layout.preferredWidth
                    }
                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true
                        QQC.Label { text: unitMobile.modelData.title; Layout.fillWidth: true }
                        QQC.Label {
                            text: unitMobile.text
                            opacity: 0.75
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                    }
                }
                onClicked: { distanceSheet.unitKind = modelData.kind; distanceSheet.open() }
            }
        }
        QQC.ComboBox {
            objectName: "profileAngleUnit"
            Kirigami.FormData.label: qsTr("Angular units:")
            textRole: "name"
            valueRole: "unit"
            model: [
                {name: qsTr("Degrees"), unit: UnitFormatter.SignedDegrees},
                {name: qsTr("Degrees (0–360°)"), unit: UnitFormatter.CompassDegrees},
                {name: qsTr("Mils"), unit: UnitFormatter.Mils}
            ]
            currentValue: page.profiles.angleUnit
            onActivated: page.profiles.angleUnit = currentValue
        }
        QQC.ComboBox {
            objectName: "profileAccessibilitySpeechRate"
            Layout.fillWidth: page.compactLayout
            Accessible.name: qsTr("Accessibility speech rate")
            Kirigami.FormData.label: qsTr("Accessibility speech rate:")
            textRole: "name"
            valueRole: "rate"
            model: [
                {name: qsTr("0.5×"), rate: 0.5},
                {name: qsTr("0.75×"), rate: 0.75},
                {name: qsTr("Normal (1×)"), rate: 1.0},
                {name: qsTr("1.25×"), rate: 1.25},
                {name: qsTr("1.5×"), rate: 1.5},
                {name: qsTr("2×"), rate: 2.0}
            ]
            currentValue: page.profiles.accessibilitySpeechRate
            onActivated: page.profiles.setAccessibilitySpeechRate(currentValue)
        }
        QQC.Button {
            objectName: "coordinateFormatsAction"
            Kirigami.FormData.label: qsTr("Coordinates:")
            text: qsTr("Coordinate formats")
            onClicked: page.coordinateFormatsRequested()
        }
        QQC.Button {
            objectName: "importApplicationProfiles"
            text: qsTr("Import app profiles")
            icon.name: "document-open"
            onClicked: page.importProfilesRequested()
        }
        QQC.Button {
            objectName: "exportApplicationProfile"
            text: qsTr("Export current profile")
            icon.name: "document-save-as"
            onClicked: page.exportProfileRequested()
        }
        ColumnLayout {
            Kirigami.FormData.label: qsTr("Available profiles:")
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: page.profiles.profiles.filter(profile => profile.id !== "default")
                ProfileSwitch {
                    id: profileSwitch
                    required property var modelData
                    readonly property string subtitle: modelData.custom
                        ? qsTr("Custom profile") : qsTr("OsmAnd profile")
                    readonly property color foreground: Kirigami.Theme.textColor
                    objectName: "enableProfile-" + modelData.id
                    text: modelData.label
                    checked: modelData.available
                    Layout.minimumHeight: page.compactLayout ? 72 : implicitHeight
                    Accessible.description: page.compactLayout ? subtitle : ""
                    onToggled: page.profiles.setAvailable(modelData.id, checked)
                    contentItem: Item {
                        readonly property real switchSpace: profileSwitch.indicator.width + profileSwitch.spacing
                        implicitWidth: profileContent.implicitWidth + switchSpace
                        implicitHeight: profileContent.implicitHeight

                        RowLayout {
                            id: profileContent
                            anchors.fill: parent
                            anchors.leftMargin: profileSwitch.mirrored ? parent.switchSpace : 0
                            anchors.rightMargin: profileSwitch.mirrored ? 0 : parent.switchSpace
                            spacing: page.compactLayout ? Kirigami.Units.largeSpacing : Kirigami.Units.mediumSpacing
                            Kirigami.Icon {
                                objectName: profileSwitch.objectName + "-icon"
                                source: profileSwitch.modelData.icon
                                isMask: true
                                color: profileSwitch.checked ? profileSwitch.modelData.color
                                                             : Qt.alpha(profileSwitch.foreground, 0.65)
                                Layout.preferredWidth: page.compactLayout ? Kirigami.Units.iconSizes.medium
                                                                          : Kirigami.Units.iconSizes.smallMedium
                                Layout.preferredHeight: Layout.preferredWidth
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                QQC.Label {
                                    text: profileSwitch.text
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                                QQC.Label {
                                    visible: page.compactLayout
                                    text: profileSwitch.subtitle
                                    color: Qt.alpha(profileSwitch.foreground, 0.75)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }
                            Rectangle {
                                visible: page.compactLayout
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: Kirigami.Units.gridUnit * 2
                                color: Qt.alpha(profileSwitch.foreground, 0.18)
                            }
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: appearance
        objectName: "profileAppearanceDialog"
        property string profileId
        property string iconId
        property color tint
        title: qsTr("Profile appearance")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                        - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true

        function begin() {
            profileId = page.profiles.active
            iconId = page.activeProfile.iconId
            tint = page.activeProfile.color
            open()
        }

        onAccepted: page.profiles.updateProfileAppearance(profileId, iconId, tint)

        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Icon") }
            RowLayout {
                Kirigami.Icon {
                    source: page.profiles.profileIcons.find(icon => icon.id === appearance.iconId)?.source ?? ""
                    isMask: true
                    color: appearance.tint
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Layout.preferredWidth
                }
                QQC.ComboBox {
                    id: appearanceIcon
                    objectName: "profileAppearanceIcon"
                    Accessible.name: qsTr("Profile icon")
                    Layout.fillWidth: true
                    model: page.profiles.profileIcons
                    textRole: "label"
                    valueRole: "id"
                    currentValue: appearance.iconId
                    onActivated: appearance.iconId = currentValue
                    delegate: QQC.MenuItem {
                        required property var modelData
                        required property int index
                        objectName: "profileAppearanceIcon-" + modelData.id
                        width: ListView.view?.width ?? implicitWidth
                        text: modelData.label
                        highlighted: appearanceIcon.highlightedIndex === index
                    }
                }
            }
            QQC.Button {
                text: qsTr("Choose color")
                onClicked: {
                    profileTint.selectedColor = appearance.tint
                    profileTint.open()
                }
            }
        }

        ColorDialog {
            id: profileTint
            objectName: "profileAppearanceColorDialog"
            title: qsTr("Profile color")
            onAccepted: appearance.tint = selectedColor
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "saveProfileAppearance"
                text: qsTr("Save")
                onClicked: appearance.accept()
            }
            QQC.Button {
                objectName: "cancelProfileAppearance"
                text: qsTr("Cancel")
                onClicked: appearance.reject()
            }
        }
    }

    QQC.Dialog {
        id: editProfile
        objectName: "editApplicationProfileDialog"
        property bool renaming: false
        property string profileId
        property bool invalidName: false
        title: renaming ? qsTr("Rename profile") : qsTr("New profile")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                        - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true

        function begin(rename) {
            renaming = rename
            profileId = page.profiles.active
            nameField.text = rename ? page.activeProfile.label : ""
            invalidName = false
            open()
        }

        onOpened: {
            nameField.forceActiveFocus()
            nameField.selectAll()
        }

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC.Label {
                visible: !editProfile.renaming
                text: qsTr("Copy settings from")
            }
            QQC.ComboBox {
                id: source
                objectName: "newApplicationProfileSource"
                Layout.fillWidth: true
                visible: !editProfile.renaming
                model: page.profiles.profiles.filter(profile => profile.available)
                textRole: "label"
                valueRole: "id"
                currentValue: editProfile.profileId
            }
            QQC.TextField {
                id: nameField
                objectName: "applicationProfileName"
                Layout.fillWidth: true
                placeholderText: qsTr("Profile name")
                Accessible.name: placeholderText
                onAccepted: if (saveName.enabled) saveName.clicked()
                onTextEdited: editProfile.invalidName = false
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: editProfile.invalidName
                text: qsTr("Choose a unique profile name.")
            }
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                id: saveName
                objectName: "saveApplicationProfile"
                text: qsTr("Save")
                enabled: nameField.text.trim().length > 0
                onClicked: {
                    if (editProfile.renaming) {
                        if (!page.profiles.renameProfile(editProfile.profileId, nameField.text)) {
                            editProfile.invalidName = true
                            return
                        }
                    } else {
                        const profile = page.profiles.createProfile(source.currentValue, nameField.text)
                        if (!profile) {
                            editProfile.invalidName = true
                            return
                        }
                        page.profiles.active = profile
                    }
                    editProfile.close()
                }
            }
            QQC.Button {
                text: qsTr("Cancel")
                onClicked: editProfile.close()
            }
        }
    }

    QQC.Dialog {
        id: deleteProfile
        objectName: "confirmApplicationProfileRemoval"
        property string profileId
        property string profileName
        title: qsTr("Delete profile?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                        - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            text: qsTr("Delete %1 and its settings?").arg(deleteProfile.profileName)
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.Dialog.Cancel
            onRejected: deleteProfile.reject()
            QQC.Button {
                objectName: "deleteApplicationProfile"
                text: qsTr("Delete")
                onClicked: {
                    page.profiles.removeProfile(deleteProfile.profileId)
                    deleteProfile.close()
                }
            }
        }
    }
}
