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
    readonly property var angleUnits: [
        {name: qsTr("Degrees"), unit: UnitFormatter.SignedDegrees},
        {name: qsTr("Degrees (0–360°)"), unit: UnitFormatter.CompassDegrees},
        {name: qsTr("Mils"), unit: UnitFormatter.Mils}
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

    component CompactUnitRow: QQC.ItemDelegate {
        id: unitRow
        required property string kind
        property string description: ""
        required property string title
        required property string iconSource
        required property int currentUnit
        required property var options
        signal applyUnit(int unit)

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
            distanceSheet.unitRow = unitRow
            distanceSheet.open()
        }
    }

    title: qsTr("App profiles")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    QQC.Popup {
        id: startupSheet
        objectName: "profileStartupSheet"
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
                    model: page.profiles.profiles.filter(profile => profile.available)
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

    QQC.Popup {
        id: orientationSheet
        objectName: "profileOrientationSheet"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        modal: true
        focus: true
        padding: 0
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        readonly property color selectionColor: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
        background: Rectangle { color: Kirigami.Theme.backgroundColor }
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
        property int selectedUnit: page.profiles.distanceUnit
        readonly property bool darkSurface: Kirigami.Theme.backgroundColor.hslLightness < 0.5
        readonly property color actionColor: darkSurface ? "#e09a38" : "#965900"
        readonly property color applyTextColor: darkSurface ? "#181818" : "#ffffff"
        readonly property color secondaryButtonColor: darkSurface ? "#303435" : "#e5e5e5"
        readonly property color selectionColor: page.activeProfile?.color ?? Kirigami.Theme.highlightColor
        background: Rectangle { color: Kirigami.Theme.backgroundColor }
        property CompactUnitRow unitRow: distanceMobile
        readonly property var options: unitRow.options
        onAboutToShow: selectedUnit = unitRow.currentUnit
        contentItem: ColumnLayout {
            spacing: 0

            QQC.Label {
                text: distanceSheet.unitRow.title
                font.bold: true
                font.pixelSize: 16
                Accessible.role: Accessible.Heading
                Layout.fillWidth: true
                Layout.margins: 16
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
                    QQC.Label {
                        objectName: "profileUnitDescription"
                        text: distanceSheet.unitRow.description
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
                            objectName: "profile" + distanceSheet.unitRow.kind + "Choice-" + modelData.unit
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
                    text: qsTr("Cancel")
                    onClicked: distanceSheet.close()
                }
                UnitSheetButton {
                    objectName: "applyProfileDistance"
                    text: qsTr("Apply")
                    highlighted: true
                    onClicked: {
                        distanceSheet.unitRow.applyUnit(distanceSheet.selectedUnit)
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
            visible: !page.compactLayout
            Kirigami.FormData.label: qsTr("Startup:")
            text: qsTr("Use last profile")
            checked: page.profiles.rememberLast
            onToggled: page.profiles.rememberLast = checked
        }
        RowLayout {
            visible: !page.compactLayout
            Kirigami.FormData.label: qsTr("Default profile:")
            QQC.ComboBox {
                id: startupProfile
                objectName: "startupApplicationProfile"
                Accessible.name: qsTr("Default profile")
                enabled: !page.profiles.rememberLast
                model: page.profiles.profiles.filter(profile => profile.available)
                textRole: "label"
                valueRole: "id"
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
            model: page.distanceUnits
            currentValue: page.profiles.distanceUnit
            onActivated: page.profiles.distanceUnit = currentValue
        }
        CompactUnitRow {
            id: distanceMobile
            kind: "Distance"
            title: qsTr("Length")
            iconSource: "units-length.svg"
            currentUnit: page.profiles.distanceUnit
            options: page.distanceUnits
            onApplyUnit: unit => page.profiles.distanceUnit = unit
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
        CompactUnitRow {
            kind: "Altitude"
            description: qsTr("Sets the display unit for altitude in widgets and statistics.")
            title: qsTr("Altitude")
            iconSource: "units-altitude.svg"
            currentUnit: page.profiles.altitudeUnit
            options: page.altitudeUnits
            onApplyUnit: unit => page.profiles.altitudeUnit = unit
        }
        CompactUnitRow {
            kind: "Speed"
            description: qsTr("Define unit of speed.")
            title: qsTr("Speed")
            iconSource: "units-speed.svg"
            currentUnit: page.profiles.speedUnit
            options: page.speedUnits
            onApplyUnit: unit => page.profiles.speedUnit = unit
        }
        QQC.ComboBox {
            objectName: "profileAngleUnit"
            Kirigami.FormData.label: qsTr("Angular units:")
            visible: !page.compactLayout
            textRole: "name"
            valueRole: "unit"
            model: page.angleUnits
            currentValue: page.profiles.angleUnit
            onActivated: page.profiles.angleUnit = currentValue
        }
        CompactUnitRow {
            kind: "Angle"
            title: qsTr("Angular unit")
            iconSource: "units-angle.svg"
            currentUnit: page.profiles.angleUnit
            options: page.angleUnits
            onApplyUnit: unit => page.profiles.angleUnit = unit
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

    QQC.Dialog {
        id: appearance
        objectName: "profileAppearanceDialog"
        property string profileId
        property string iconId
        property color tint
        property int locationRadiusVisibility
        title: qsTr("Profile appearance")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                        - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true

        function begin() {
            profileId = page.profiles.active
            iconId = page.activeProfile.iconId
            tint = page.activeProfile.color
            locationRadiusVisibility = page.mapView.locationRadiusVisibility
            open()
        }

        onAccepted: {
            page.profiles.updateProfileAppearance(profileId, iconId, tint)
            if (profileId === page.profiles.active)
                page.mapView.locationRadiusVisibility = locationRadiusVisibility
        }

        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Location radius") }
            QQC.ComboBox {
                objectName: "profileLocationRadiusVisibility"
                Accessible.name: qsTr("Location radius visibility")
                Layout.fillWidth: true
                model: [qsTr("Off"), qsTr("Resting position"), qsTr("Navigation position"), qsTr("Resting and navigation")]
                currentIndex: appearance.locationRadiusVisibility
                onActivated: appearance.locationRadiusVisibility = currentIndex
            }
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
