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
    property bool showAvailableProfiles: false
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
    readonly property var availableProfileOptions: profiles.profiles.filter(profile => profile.available)

    Component.onCompleted: {
        if (showAvailableProfiles)
            Qt.callLater(() => {
                const y = availableProfiles.mapToItem(flickable.contentItem, 0, 0).y
                flickable.contentY = Math.min(y, flickable.originY
                                               + Math.max(0, flickable.contentHeight - flickable.height))
            })
    }

    component ProfileSwitch: ContrastSwitchDelegate {
        Layout.fillWidth: true
    }

    component StartupChoice: QQC.RadioDelegate {
        id: startupChoice
        Layout.fillWidth: true
        implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
        indicator: Rectangle {
            x: startupChoice.mirrored ? startupChoice.leftPadding : startupChoice.width - width - startupChoice.rightPadding
            y: (startupChoice.height - height) / 2
            implicitWidth: 20
            implicitHeight: 20
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: startupChoice.checked ? (page.activeProfile?.color ?? Kirigami.Theme.highlightColor)
                                                : Qt.alpha(Kirigami.Theme.textColor, 0.55)
            Accessible.ignored: true
            Rectangle {
                anchors.centerIn: parent
                width: 10
                height: width
                radius: width / 2
                color: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
                visible: startupChoice.checked
            }
        }
    }

    component CompactUnitRow: QQC.ItemDelegate {
        id: unitRow
        required property string kind
        property string description: ""
        required property string title
        required property string iconSource
        required property int currentUnit
        required property var options

        objectName: "profile" + kind + "UnitMobile"
        visible: page.compactLayout
        Layout.fillWidth: true
        text: options.find(option => option.unit === currentUnit)?.name ?? ""
        Accessible.name: qsTr("%1: %2").arg(title).arg(text)
        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Icon {
                source: Qt.resolvedUrl(unitRow.iconSource)
                isMask: true
                color: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                QQC.Label { text: unitRow.title; Layout.fillWidth: true }
                QQC.Label {
                    text: unitRow.text
                    opacity: 0.75
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
        onClicked: {
            distanceSheet.openFor(unitRow)
        }
    }

    title: qsTr("App profiles")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component ProfileMobileSheet: QQC.Popup {
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        modal: true
        focus: true
        padding: 0
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        background: Rectangle { color: Kirigami.Theme.backgroundColor }
    }

    ProfileMobileSheet {
        id: startupSheet
        objectName: "profileStartupSheet"
        contentItem: QQC.ScrollView {
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 0
                QQC.Label {
                    text: qsTr("Default profile")
                    font.bold: true
                    Layout.fillWidth: true
                    Layout.margins: 16
                }
                QQC.Label {
                    text: qsTr("Select the profile that will be used on application start.")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 8
                }
                StartupChoice {
                    objectName: "profileStartupLastUsed"
                    text: qsTr("Last used")
                    checked: page.profiles.rememberLast
                    Layout.fillWidth: true
                    onClicked: {
                        page.profiles.rememberLast = true
                        startupSheet.close()
                    }
                }
                Repeater {
                    model: page.availableProfileOptions
                    StartupChoice {
                        required property var modelData
                        objectName: "profileStartupChoice-" + modelData.id
                        text: modelData.label
                        checked: !page.profiles.rememberLast && page.profiles.startup === modelData.id
                        Layout.fillWidth: true
                        onClicked: {
                            page.profiles.startup = modelData.id
                            page.profiles.rememberLast = false
                            startupSheet.close()
                        }
                    }
                }
            }
        }
    }

    ProfileMobileSheet {
        id: orientationSheet
        objectName: "profileOrientationSheet"
        readonly property color selectionColor: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
        contentItem: QQC.ScrollView {
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 0
                QQC.Label {
                    text: qsTr("Rotate map to:")
                    font.bold: true
                    Accessible.role: Accessible.Heading
                    Layout.fillWidth: true
                    Layout.margins: 16
                }
                QQC.Label {
                    text: qsTr("Double tap the compass button to switch the map orientation mode.")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 8
                }
                Repeater {
                    model: page.orientationModes
                    QQC.RadioDelegate {
                        id: choice
                        required property var modelData
                        objectName: "profileOrientationChoice-" + modelData.mode
                        text: modelData.name
                        checked: page.mapView.orientation === modelData.mode
                        Layout.fillWidth: true
                        implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
                        contentItem: RowLayout {
                            spacing: 12
                            Image {
                                objectName: "profileOrientationIcon"
                                source: Qt.resolvedUrl("compass-" + choice.modelData.icon
                                    + (Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? "-night.svg" : "-day.svg"))
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24
                            }
                            QQC.Label {
                                text: choice.text
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Item { Layout.preferredWidth: choice.indicator.width + choice.spacing }
                        }
                        indicator: Rectangle {
                            x: choice.mirrored ? choice.leftPadding : choice.width - width - choice.rightPadding
                            y: (choice.height - height) / 2
                            implicitWidth: 20
                            implicitHeight: 20
                            radius: width / 2
                            color: "transparent"
                            border.width: 2
                            border.color: choice.checked ? orientationSheet.selectionColor
                                : Qt.alpha(Kirigami.Theme.textColor, 0.55)
                            Accessible.ignored: true
                            Rectangle {
                                anchors.centerIn: parent
                                width: 10
                                height: width
                                radius: width / 2
                                color: orientationSheet.selectionColor
                                visible: choice.checked
                            }
                        }
                        onClicked: {
                            page.mapView.orientation = modelData.mode
                            orientationSheet.close()
                        }
                    }
                }
            }
        }
    }

    ProfileUnitSheet {
        id: distanceSheet
        initialUnit: page.profiles.distanceUnit
        unitRow: distanceMobile
        selectionColor: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
        onUnitApplied: (kind, unit) => {
            switch (kind) {
            case "Distance":
                page.profiles.distanceUnit = unit
                break
            case "Speed":
                page.profiles.speedUnit = unit
                break
            case "Altitude":
                page.profiles.altitudeUnit = unit
                break
            case "Angle":
                page.profiles.angleUnit = unit
                break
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
            AvailableProfileCombo {
                objectName: "activeApplicationProfile"
                profileOptions: page.availableProfileOptions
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
            onClicked: appearance.begin(page.activeProfile)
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
            visible: !page.compactLayout
            Kirigami.FormData.label: qsTr("Startup:")
            text: qsTr("Use last profile")
            checked: page.profiles.rememberLast
            onToggled: page.profiles.rememberLast = checked
        }
        RowLayout {
            visible: !page.compactLayout
            Kirigami.FormData.label: qsTr("Default profile:")
            AvailableProfileCombo {
                id: startupProfile
                objectName: "startupApplicationProfile"
                profileOptions: page.availableProfileOptions
                Accessible.name: qsTr("Default profile")
                enabled: !page.profiles.rememberLast
                currentValue: page.profiles.startup
                onActivated: page.profiles.startup = currentValue
                contentItem: QQC.Label {
                    leftPadding: startupProfile.mirrored ? 0 : Kirigami.Units.mediumSpacing
                    rightPadding: startupProfile.mirrored ? Kirigami.Units.mediumSpacing : 0
                    text: startupProfile.displayText
                    font: startupProfile.font
                    color: startupProfile.enabled ? page.Kirigami.Theme.textColor
                                                  : Qt.alpha(page.Kirigami.Theme.textColor, 0.72)
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
        }
        QQC.Button {
            objectName: "profileStartupMobile"
            visible: page.compactLayout
            Layout.fillWidth: true
            Kirigami.FormData.label: qsTr("Default profile:")
            text: page.profiles.rememberLast ? qsTr("Last used")
                : (page.profiles.profiles.find(profile => profile.id === page.profiles.startup)?.label ?? "")
            Accessible.name: qsTr("Default profile: %1").arg(text)
            onClicked: startupSheet.open()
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
            Kirigami.FormData.label: qsTr("Rotate map to:")
            visible: !page.compactLayout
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
        QQC.Button {
            objectName: "profileMapOrientationMobile"
            Kirigami.FormData.label: qsTr("Rotate map to:")
            visible: page.compactLayout
            Layout.fillWidth: true
            text: page.orientationModes.find(option => option.mode === page.mapView.orientation)?.name ?? ""
            Accessible.name: qsTr("Rotate map to:") + " " + text
            onClicked: orientationSheet.open()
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
            // Keep keyboard navigation on the combo while Breeze shows its popup.
            popup.focus: false
            FontMetrics {
                id: distanceUnitMetrics
                font: distanceUnit.font
            }
            popup.width: Math.min(page.width, Math.max(distanceUnit.width,
                ...distanceUnit.model.map(option => distanceUnitMetrics.advanceWidth(option.name)
                    + 2 * Kirigami.Units.gridUnit)))
            textRole: "name"
            valueRole: "unit"
            model: distanceSheet.distanceUnits
            currentValue: page.profiles.distanceUnit
            onActivated: page.profiles.distanceUnit = currentValue
        }
        CompactUnitRow {
            id: distanceMobile
            kind: "Distance"
            title: qsTr("Length")
            iconSource: "units-length.svg"
            currentUnit: page.profiles.distanceUnit
            options: distanceSheet.distanceUnits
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
            model: distanceSheet.speedUnits
            currentValue: page.profiles.speedUnit
            onActivated: page.profiles.speedUnit = currentValue
        }
        QQC.ComboBox {
            objectName: "profileAltitudeUnit"
            Kirigami.FormData.label: qsTr("Units of altitude:")
            visible: !page.compactLayout
            textRole: "name"
            valueRole: "unit"
            model: distanceSheet.altitudeUnits
            currentValue: page.profiles.altitudeUnit
            onActivated: page.profiles.altitudeUnit = currentValue
        }
        CompactUnitRow {
            kind: "Altitude"
            description: qsTr("Sets the display unit for altitude in widgets and statistics.")
            title: qsTr("Altitude")
            iconSource: "units-altitude.svg"
            currentUnit: page.profiles.altitudeUnit
            options: distanceSheet.altitudeUnits
        }
        CompactUnitRow {
            kind: "Speed"
            description: qsTr("Define unit of speed.")
            title: qsTr("Speed")
            iconSource: "units-speed.svg"
            currentUnit: page.profiles.speedUnit
            options: distanceSheet.speedUnits
        }
        QQC.ComboBox {
            objectName: "profileAngleUnit"
            Kirigami.FormData.label: qsTr("Angular units:")
            visible: !page.compactLayout
            textRole: "name"
            valueRole: "unit"
            model: distanceSheet.angleUnits
            currentValue: page.profiles.angleUnit
            onActivated: page.profiles.angleUnit = currentValue
        }
        CompactUnitRow {
            kind: "Angle"
            title: qsTr("Angular unit")
            iconSource: "units-angle.svg"
            currentUnit: page.profiles.angleUnit
            options: distanceSheet.angleUnits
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
            text: page.profiles.coordinateFormatTitle(page.profiles.coordinateFormatIds[0])
            Accessible.name: qsTr("%1: %2").arg(qsTr("Coordinate formats")).arg(text)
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
            id: availableProfiles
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

    ProfileAppearanceDialog {
        id: appearance
        profiles: page.profiles
        mapView: page.mapView
    }

    ProfileEditDialog {
        id: editProfile
        profiles: page.profiles
        activeProfile: page.activeProfile
        profileOptions: page.availableProfileOptions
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
