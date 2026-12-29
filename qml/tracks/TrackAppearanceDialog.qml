pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: appearanceDialog
    required property Tracks tracks
    required property int trackRow
    required property real pageWidth
    required property real pageHeight
    property string unsupportedColoring: ""
    property bool coloringChanged: false
    property string entryIdentity: ""
    title: qsTranslate("TrackOverviewPage", "Track appearance")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(appearanceDialog.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, pageHeight - 2 * Kirigami.Units.largeSpacing)
    horizontalPadding: Kirigami.Units.gridUnit
    verticalPadding: Kirigami.Units.largeSpacing
    modal: true
    onOpened: scroll.contentItem.contentY = 0
    onAboutToShow: {
        entryIdentity = appearanceDialog.tracks.entryIdentity(appearanceDialog.trackRow)
        const appearance = appearanceDialog.tracks.appearance(appearanceDialog.trackRow)
        trackArrows.checked = appearance.showArrows ?? false
        trackLineStyle.currentIndex = Math.max(0, trackLineStyle.indexOfValue(appearance.lineStyle ?? "solid"))
        trackEndpoints.checked = appearance.showStartFinish ?? true
        track3d.currentIndex = Math.max(0, track3d.indexOfValue(appearance.visualization ?? ""))
        track3dLine.currentIndex = Math.max(0, track3dLine.indexOfValue(appearance.linePosition ?? "top"))
        track3dWall.currentIndex = Math.max(0, track3dWall.indexOfValue(appearance.wallColor ?? "none"))
        track3dHeight.value = appearance.fixedHeight ?? 1000
        track3dScale.value = Math.round((appearance.exaggeration ?? 1) * 10)
        trackColoring.currentIndex = Math.max(0, trackColoring.indexOfValue(appearance.coloring ?? ""))
        trackPalette.currentIndex = Math.max(0, trackPalette.indexOfValue(appearance.gradientPalette ?? ""))
        appearanceDialog.unsupportedColoring = appearance.unsupportedColoring ?? ""
        appearanceDialog.coloringChanged = false
        trackColor.currentIndex = Math.max(0, trackColor.indexOfValue(appearance.color ?? ""))
        const width = appearance.width ?? ""
        const preset = trackWidth.indexOfValue(width)
        trackWidth.currentIndex = preset >= 0 ? preset : trackWidth.count - 1
        customWidth.value = preset >= 0 ? 6 : Number(width)
    }

    contentItem: QQC.ScrollView {
      id: scroll
      objectName: "trackAppearanceScroll"
      contentWidth: availableWidth
      implicitHeight: appearanceContent.implicitHeight
      clip: true
      ColumnLayout {
        id: appearanceContent
        width: scroll.availableWidth
        QQC.Label { text: qsTranslate("TrackOverviewPage", "Coloring") }
        Kirigami.InlineMessage {
            objectName: "unsupportedTrackColoring"
            Layout.fillWidth: true
            visible: appearanceDialog.unsupportedColoring.length > 0 && !appearanceDialog.coloringChanged
            text: qsTranslate("TrackOverviewPage", "This track uses an unsupported route-info coloring. It will be retained unless you choose another coloring.")
            type: Kirigami.MessageType.Warning
        }
        TrackAppearanceChoice {
            id: trackColoring
            objectName: "trackColoring"
            Accessible.name: qsTranslate("TrackOverviewPage", "Track coloring")
            model: [
                { name: qsTranslate("TrackOverviewPage", "Solid color"), value: "" },
                { name: qsTranslate("TrackOverviewPage", "Speed"), value: "speed" },
                { name: qsTranslate("TrackOverviewPage", "Elevation"), value: "elevation" },
                { name: qsTranslate("TrackOverviewPage", "Slope"), value: "slope" },
                { name: qsTranslate("TrackOverviewPage", "Surface"), value: "routeInfo_surface" },
                { name: qsTranslate("TrackOverviewPage", "Road type"), value: "routeInfo_roadClass" },
                { name: qsTranslate("TrackOverviewPage", "Smoothness"), value: "routeInfo_smoothness" },
                { name: qsTranslate("TrackOverviewPage", "Surface firmness"), value: "routeInfo_tracktype" },
                { name: qsTranslate("TrackOverviewPage", "Winter and ice roads"), value: "routeInfo_winter_ice_road" }
            ]
            onActivated: {
                appearanceDialog.coloringChanged = true
                if (currentValue !== "")
                    trackLineStyle.currentIndex = 0
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: trackColoring.currentValue === "speed"
            wrapMode: Text.WordWrap
            text: qsTranslate("TrackOverviewPage", "Speed is colored green to red. Points without speed are gray.")
        }
        QQC.Label {
            visible: trackPalette.visible
            text: qsTranslate("TrackOverviewPage", "Gradient palette")
        }
        TrackAppearanceChoice {
            id: trackPalette
            objectName: "trackGradientPalette"
            visible: trackColoring.currentValue === "speed" || trackColoring.currentValue === "elevation"
                || trackColoring.currentValue === "slope"
            Accessible.name: qsTranslate("TrackOverviewPage", "Track gradient palette")
            model: appearanceDialog.tracks.gradientPalettes(trackColoring.currentValue ?? "")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: trackColoring.currentValue === "elevation"
            wrapMode: Text.WordWrap
            text: qsTranslate("TrackOverviewPage", "Elevation is colored green to red. Points without elevation are gray.")
        }
        QQC.Label { text: qsTranslate("TrackOverviewPage", "Color") }
        QQC.ComboBox {
            id: trackColor
            objectName: "trackColor"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Track color")
            textRole: "name"
            valueRole: "value"
            // The default solid palette from OsmAnd's DefaultColors.
            model: [
                { name: qsTranslate("TrackOverviewPage", "Original"), value: "" },
                { name: qsTranslate("TrackOverviewPage", "Dark yellow"), value: "#eecc22" },
                { name: qsTranslate("TrackOverviewPage", "Red"), value: "#d00d0d" },
                { name: qsTranslate("TrackOverviewPage", "Orange"), value: "#ff5020" },
                { name: qsTranslate("TrackOverviewPage", "Yellow"), value: "#eeee10" },
                { name: qsTranslate("TrackOverviewPage", "Light green"), value: "#88e030" },
                { name: qsTranslate("TrackOverviewPage", "Green"), value: "#00842b" },
                { name: qsTranslate("TrackOverviewPage", "Light blue"), value: "#10c0f0" },
                { name: qsTranslate("TrackOverviewPage", "Blue"), value: "#1010a0" },
                { name: qsTranslate("TrackOverviewPage", "Purple"), value: "#a71de1" },
                { name: qsTranslate("TrackOverviewPage", "Pink"), value: "#e044bb" },
                { name: qsTranslate("TrackOverviewPage", "Brown"), value: "#8e2512" },
                { name: qsTranslate("TrackOverviewPage", "Black"), value: "#000001" }
            ]
        }
        QQC.Label { text: qsTranslate("TrackOverviewPage", "Width") }
        QQC.ComboBox {
            id: trackWidth
            objectName: "trackWidth"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Track width")
            textRole: "name"
            valueRole: "value"
            model: [
                { name: qsTranslate("TrackOverviewPage", "Original"), value: "" },
                { name: qsTranslate("TrackOverviewPage", "Thin"), value: "thin" },
                { name: qsTranslate("TrackOverviewPage", "Medium"), value: "medium" },
                { name: qsTranslate("TrackOverviewPage", "Bold"), value: "bold" },
                { name: qsTranslate("TrackOverviewPage", "Custom"), value: "custom" }
            ]
        }
        QQC.SpinBox {
            id: customWidth
            objectName: "customTrackWidth"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Custom track width")
            visible: trackWidth.currentValue === "custom"
            from: 1
            to: 24
            editable: true
        }
        QQC.ComboBox {
            id: trackLineStyle
            objectName: "trackLineStyle"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Track line style")
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TrackOverviewPage", "Line: Solid"), value: "solid" },
                { name: qsTranslate("TrackOverviewPage", "Line: Dashed"), value: "dashed" },
                { name: qsTranslate("TrackOverviewPage", "Line: Dotted"), value: "dotted" }
            ]
            onActivated: {
                if (currentValue !== "solid")
                    trackColoring.currentIndex = 0
            }
        }
        QQC.CheckBox {
            id: trackArrows
            objectName: "trackShowArrows"
            Layout.fillWidth: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 2
            text: qsTranslate("TrackOverviewPage", "Direction arrows")
        }
        QQC.CheckBox {
            id: trackEndpoints
            objectName: "trackShowStartFinish"
            Layout.fillWidth: true
            Layout.minimumHeight: Kirigami.Units.gridUnit * 2
            text: qsTranslate("TrackOverviewPage", "Start and finish icons")
        }
        TrackAppearanceChoice {
            id: track3d
            objectName: "track3dVisualization"
            Accessible.name: qsTranslate("TrackOverviewPage", "Track 3D visualization")
            model: [
                { name: qsTranslate("TrackOverviewPage", "3D: None"), value: "" },
                { name: qsTranslate("TrackOverviewPage", "3D: Altitude"), value: "altitude" },
                { name: qsTranslate("TrackOverviewPage", "3D: Speed"), value: "speed" },
                { name: qsTranslate("TrackOverviewPage", "3D: Heart rate"), value: "heart_rate" },
                { name: qsTranslate("TrackOverviewPage", "3D: Bicycle cadence"), value: "cadence" },
                { name: qsTranslate("TrackOverviewPage", "3D: Bicycle power"), value: "power" },
                { name: qsTranslate("TrackOverviewPage", "3D: Temperature"), value: "temperature" },
                { name: qsTranslate("TrackOverviewPage", "3D: Sensor speed"), value: "sensor_speed" },
                { name: qsTranslate("TrackOverviewPage", "3D: Fixed height"), value: "fixed_height" }
            ]
        }
        QQC.ComboBox {
            id: track3dLine
            objectName: "track3dLine"
            Accessible.name: qsTranslate("TrackOverviewPage", "Track 3D line position")
            Layout.fillWidth: true
            visible: track3d.currentValue !== ""
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TrackOverviewPage", "Line: Top"), value: "top" },
                { name: qsTranslate("TrackOverviewPage", "Line: Bottom"), value: "bottom" },
                { name: qsTranslate("TrackOverviewPage", "Line: Top and bottom"), value: "top_bottom" }
            ]
        }
        TrackAppearanceChoice {
            id: track3dWall
            objectName: "track3dWall"
            Accessible.name: qsTranslate("TrackOverviewPage", "Track 3D wall color")
            visible: track3d.currentValue !== ""
            model: [
                { name: qsTranslate("TrackOverviewPage", "Wall: None"), value: "none" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Solid"), value: "solid" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Upward gradient"), value: "upward_gradient" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Downward gradient"), value: "downward_gradient" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Altitude"), value: "altitude" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Speed"), value: "speed" },
                { name: qsTranslate("TrackOverviewPage", "Wall: Slope"), value: "slope" }
            ]
        }
        QQC.SpinBox {
            id: track3dHeight
            objectName: "track3dHeight"
            Layout.fillWidth: true
            visible: track3d.currentValue === "fixed_height"
            from: 1; to: 10000; editable: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Wall height in meters")
        }
        QQC.SpinBox {
            id: track3dScale
            objectName: "track3dScale"
            Layout.fillWidth: true
            visible: track3d.currentValue !== "" && track3d.currentValue !== "fixed_height"
            from: 1; to: 100; editable: true
            Accessible.name: qsTranslate("TrackOverviewPage", "Vertical exaggeration in tenths")
        }
      }
    }

    footer: ColumnLayout {
        spacing: 0
        Kirigami.InlineMessage {
            objectName: "trackAppearanceError"
            Layout.fillWidth: true
            Layout.leftMargin: appearanceDialog.leftPadding
            Layout.rightMargin: appearanceDialog.rightPadding
            visible: appearanceDialog.tracks.error.length > 0
            text: appearanceDialog.tracks.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: appearanceDialog.leftPadding
            Layout.rightMargin: appearanceDialog.rightPadding
            Layout.topMargin: Kirigami.Units.largeSpacing
            Layout.bottomMargin: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.largeSpacing
            QQC.Button {
                objectName: "cancelTrackAppearance"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
                text: qsTranslate("Main", "Cancel")
                Accessible.name: text
                onClicked: appearanceDialog.reject()
            }
            QQC.Button {
                objectName: "saveTrackAppearance"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumHeight: Kirigami.Units.gridUnit * 2.5
                text: qsTranslate("TrackOverviewPage", "Apply")
                Accessible.name: text
                onClicked: appearanceDialog.applyAppearance()
            }
        }
    }

    function applyAppearance() {
        const changes = {
            color: trackColor.currentValue,
            width: trackWidth.currentValue === "custom" ? String(customWidth.value) : trackWidth.currentValue,
            lineStyle: trackLineStyle.currentValue,
            showArrows: trackArrows.checked,
            showStartFinish: trackEndpoints.checked,
            visualization: track3d.currentValue,
            linePosition: track3dLine.currentValue,
            wallColor: track3dWall.currentValue,
            fixedHeight: track3dHeight.value,
            exaggeration: track3dScale.value / 10
        }
        if (!unsupportedColoring || coloringChanged)
            changes.coloring = trackColoring.currentValue
        if (trackPalette.visible)
            changes.gradientPalette = trackPalette.currentValue ?? ""
        if (tracks.setAppearanceForIdentity(entryIdentity, changes))
            close()
    }
}
