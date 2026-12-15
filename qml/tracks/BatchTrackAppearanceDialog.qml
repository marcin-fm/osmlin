pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: batchAppearance

    required property Tracks tracks
    required property real pageWidth
    required property real pageHeight
    signal changesSaved()

    function start(files: list<string>) {
        pendingFiles = files
        open()
    }

    objectName: "batchTrackAppearance"
    title: qsTranslate("TracksPage", "Track appearance")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(batchAppearance.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true
    standardButtons: QQC.Dialog.Cancel
    property list<string> pendingFiles: []
    onAboutToShow: {
        batchAppearanceScroll.contentItem.contentY = 0
        batchColor.currentIndex = 0
        batchWidth.currentIndex = 0
        batchColoring.currentIndex = 0
        batchPalette.currentIndex = 0
        batchArrows.currentIndex = 0
        batchLineStyle.currentIndex = 0
        batchSplit.currentIndex = 0
        batchSplitInterval.value = 1000
        batchEndpoints.currentIndex = 0
        batch3d.currentIndex = 0
        batch3dLine.currentIndex = 0
        batch3dWall.currentIndex = 0
        batchHeightEnabled.checked = false
        batchScaleEnabled.checked = false
        batchHeight.value = 1000
        batchScale.value = 10
        batchCustomWidth.value = 6
    }
    contentItem: QQC.ScrollView {
      id: batchAppearanceScroll
      objectName: "batchTrackAppearanceScroll"
      implicitHeight: Math.min(batchAppearance.pageHeight * 0.72, batchAppearanceContent.implicitHeight)
      clip: true
      ColumnLayout {
        id: batchAppearanceContent
        width: parent.width
        QQC.Label { text: qsTranslate("TracksPage", "Coloring") }
        TrackAppearanceChoice {
            id: batchColoring
            objectName: "batchTrackColoring"
            Accessible.name: qsTranslate("TracksPage", "Track coloring")
            model: [
                { name: qsTranslate("TracksPage", "Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Solid color"), value: "" },
                { name: qsTranslate("TracksPage", "Speed"), value: "speed" },
                { name: qsTranslate("TracksPage", "Elevation"), value: "elevation" },
                { name: qsTranslate("TracksPage", "Slope"), value: "slope" },
                { name: qsTranslate("TracksPage", "Surface"), value: "routeInfo_surface" },
                { name: qsTranslate("TracksPage", "Road type"), value: "routeInfo_roadClass" },
                { name: qsTranslate("TracksPage", "Smoothness"), value: "routeInfo_smoothness" },
                { name: qsTranslate("TracksPage", "Surface firmness"), value: "routeInfo_tracktype" },
                { name: qsTranslate("TracksPage", "Winter and ice roads"), value: "routeInfo_winter_ice_road" }
            ]
            onActivated: {
                if (currentValue === "speed" || currentValue === "elevation" || currentValue === "slope" || currentValue.startsWith("routeInfo_"))
                    batchLineStyle.currentIndex = 1
            }
        }
        QQC.Label {
            visible: batchPalette.visible
            text: qsTranslate("TracksPage", "Gradient palette")
        }
        TrackAppearanceChoice {
            id: batchPalette
            objectName: "batchTrackPalette"
            visible: batchColoring.currentValue === "speed" || batchColoring.currentValue === "elevation"
                || batchColoring.currentValue === "slope"
            Accessible.name: qsTranslate("TracksPage", "Track gradient palette")
            model: [{ name: qsTranslate("TracksPage", "Unchanged"), value: "unchanged" }].concat(
                       batchAppearance.tracks.gradientPalettes(batchColoring.currentValue ?? ""))
        }
        QQC.Label { text: qsTranslate("TracksPage", "Color") }
        QQC.ComboBox {
            id: batchColor
            objectName: "batchTrackColor"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Track color")
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TracksPage", "Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Original"), value: "" },
                { name: qsTranslate("TracksPage", "Dark yellow"), value: "#eecc22" },
                { name: qsTranslate("TracksPage", "Red"), value: "#d00d0d" },
                { name: qsTranslate("TracksPage", "Orange"), value: "#ff5020" },
                { name: qsTranslate("TracksPage", "Yellow"), value: "#eeee10" },
                { name: qsTranslate("TracksPage", "Light green"), value: "#88e030" },
                { name: qsTranslate("TracksPage", "Green"), value: "#00842b" },
                { name: qsTranslate("TracksPage", "Light blue"), value: "#10c0f0" },
                { name: qsTranslate("TracksPage", "Blue"), value: "#1010a0" },
                { name: qsTranslate("TracksPage", "Purple"), value: "#a71de1" },
                { name: qsTranslate("TracksPage", "Pink"), value: "#e044bb" },
                { name: qsTranslate("TracksPage", "Brown"), value: "#8e2512" },
                { name: qsTranslate("TracksPage", "Black"), value: "#000001" }
            ]
        }
        QQC.Label { text: qsTranslate("TracksPage", "Width") }
        QQC.ComboBox {
            id: batchWidth
            objectName: "batchTrackWidth"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Track width")
            textRole: "name"; valueRole: "value"
            delegate: QQC.ItemDelegate {
                required property var modelData
                required property int index
                objectName: "batchTrackWidth-" + modelData.value
                width: batchWidth.width
                text: modelData.name
                highlighted: batchWidth.highlightedIndex === index
            }
            model: [
                { name: qsTranslate("TracksPage", "Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Original"), value: "" },
                { name: qsTranslate("TracksPage", "Thin"), value: "thin" },
                { name: qsTranslate("TracksPage", "Medium"), value: "medium" },
                { name: qsTranslate("TracksPage", "Bold"), value: "bold" },
                { name: qsTranslate("TracksPage", "Custom"), value: "custom" }
            ]
        }
        QQC.SpinBox {
            id: batchCustomWidth
            objectName: "batchCustomTrackWidth"
            Accessible.name: qsTranslate("TracksPage", "Custom track width")
            Layout.fillWidth: true
            visible: batchWidth.currentValue === "custom"
            from: 1; to: 24; editable: true
        }
        QQC.ComboBox {
            id: batchLineStyle
            objectName: "batchTrackLineStyle"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Track line style")
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TracksPage", "Line: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Line: Solid"), value: "solid" },
                { name: qsTranslate("TracksPage", "Line: Dashed"), value: "dashed" },
                { name: qsTranslate("TracksPage", "Line: Dotted"), value: "dotted" }
            ]
            onActivated: {
                if (currentValue === "dashed" || currentValue === "dotted")
                    batchColoring.currentIndex = 1
            }
        }
        QQC.Label { text: qsTranslate("TracksPage", "Direction arrows") }
        TrackAppearanceChoice {
            id: batchArrows
            objectName: "batchTrackArrows"
            Accessible.name: qsTranslate("TracksPage", "Track direction arrows")
            model: [
                { name: qsTranslate("TracksPage", "Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Show"), value: "show" },
                { name: qsTranslate("TracksPage", "Hide"), value: "hide" }
            ]
        }
        TrackAppearanceChoice {
            id: batchEndpoints
            objectName: "batchTrackEndpoints"
            Accessible.name: qsTranslate("TracksPage", "Track start and finish")
            model: [
                { name: qsTranslate("TracksPage", "Start/finish: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Start/finish: Show"), value: "show" },
                { name: qsTranslate("TracksPage", "Start/finish: Hide"), value: "hide" }
            ]
        }
        TrackAppearanceChoice {
            id: batch3d
            objectName: "batchTrack3d"
            Accessible.name: qsTranslate("TracksPage", "Track 3D visualization")
            model: [
                { name: qsTranslate("TracksPage", "3D: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "3D: None"), value: "" },
                { name: qsTranslate("TracksPage", "3D: Altitude"), value: "altitude" },
                { name: qsTranslate("TracksPage", "3D: Speed"), value: "speed" },
                { name: qsTranslate("TracksPage", "3D: Heart rate"), value: "heart_rate" },
                { name: qsTranslate("TracksPage", "3D: Bicycle cadence"), value: "cadence" },
                { name: qsTranslate("TracksPage", "3D: Bicycle power"), value: "power" },
                { name: qsTranslate("TracksPage", "3D: Temperature"), value: "temperature" },
                { name: qsTranslate("TracksPage", "3D: Sensor speed"), value: "sensor_speed" },
                { name: qsTranslate("TracksPage", "3D: Fixed height"), value: "fixed_height" }
            ]
        }
        QQC.ComboBox {
            id: batch3dLine
            objectName: "batchTrack3dLine"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Track 3D line position")
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TracksPage", "Line: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Line: Top"), value: "top" },
                { name: qsTranslate("TracksPage", "Line: Bottom"), value: "bottom" },
                { name: qsTranslate("TracksPage", "Line: Top and bottom"), value: "top_bottom" }
            ]
        }
        QQC.ComboBox {
            id: batch3dWall
            objectName: "batchTrack3dWall"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Track 3D wall color")
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TracksPage", "Wall: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Wall: None"), value: "none" },
                { name: qsTranslate("TracksPage", "Wall: Solid"), value: "solid" },
                { name: qsTranslate("TracksPage", "Wall: Upward gradient"), value: "upward_gradient" },
                { name: qsTranslate("TracksPage", "Wall: Downward gradient"), value: "downward_gradient" },
                { name: qsTranslate("TracksPage", "Wall: Altitude"), value: "altitude" },
                { name: qsTranslate("TracksPage", "Wall: Speed"), value: "speed" },
                { name: qsTranslate("TracksPage", "Wall: Slope"), value: "slope" }
            ]
        }
        QQC.CheckBox {
            id: batchHeightEnabled
            objectName: "batchTrack3dHeightEnabled"
            text: qsTranslate("TracksPage", "Change wall height (meters)")
        }
        QQC.SpinBox {
            id: batchHeight
            objectName: "batchTrack3dHeight"
            Accessible.name: qsTranslate("TracksPage", "Track wall height in meters")
            enabled: batchHeightEnabled.checked
            from: 1; to: 10000; editable: true
        }
        QQC.CheckBox {
            id: batchScaleEnabled
            objectName: "batchTrack3dScaleEnabled"
            text: qsTranslate("TracksPage", "Change vertical exaggeration (tenths)")
        }
        QQC.SpinBox {
            id: batchScale
            objectName: "batchTrack3dScale"
            Accessible.name: qsTranslate("TracksPage", "Track vertical exaggeration in tenths")
            enabled: batchScaleEnabled.checked
            from: 1; to: 100; editable: true
        }
        QQC.ComboBox {
            id: batchSplit
            objectName: "batchTrackSplit"
            Accessible.name: qsTranslate("TracksPage", "Track split")
            Layout.fillWidth: true
            textRole: "name"; valueRole: "value"
            model: [
                { name: qsTranslate("TracksPage", "Split: Unchanged"), value: "unchanged" },
                { name: qsTranslate("TracksPage", "Split: None"), value: "no_split" },
                { name: qsTranslate("TracksPage", "Split: Distance (meters)"), value: "distance" },
                { name: qsTranslate("TracksPage", "Split: Time (seconds)"), value: "time" },
                { name: qsTranslate("TracksPage", "Split: Uphill and downhill"), value: "uphill_downhill" }
            ]
        }
        QQC.SpinBox {
            id: batchSplitInterval
            objectName: "batchTrackSplitInterval"
            Accessible.name: batchSplit.currentValue === "time"
                             ? qsTranslate("TracksPage", "Track split interval in seconds")
                             : qsTranslate("TracksPage", "Track split interval in meters")
            visible: batchSplit.currentValue === "distance" || batchSplit.currentValue === "time"
            from: 1; to: 100000; editable: true
        }
        Kirigami.InlineMessage {
            objectName: "batchTrackAppearanceError"
            Layout.fillWidth: true
            visible: batchAppearance.tracks.error.length > 0
            text: batchAppearance.tracks.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.Button {
            objectName: "applyBatchTrackAppearance"
            Layout.alignment: Qt.AlignRight
            text: qsTranslate("TracksPage", "Apply")
            onClicked: {
                const changes = {}
                if (batchColor.currentValue !== "unchanged")
                    changes.color = batchColor.currentValue
                if (batchColoring.currentValue !== "unchanged")
                    changes.coloring = batchColoring.currentValue
                if (batchPalette.visible && batchPalette.currentValue !== "unchanged")
                    changes.gradientPalette = batchPalette.currentValue
                if (batchArrows.currentValue !== "unchanged")
                    changes.showArrows = batchArrows.currentValue === "show"
                if (batchLineStyle.currentValue !== "unchanged")
                    changes.lineStyle = batchLineStyle.currentValue
                if (batchEndpoints.currentValue !== "unchanged")
                    changes.showStartFinish = batchEndpoints.currentValue === "show"
                if (batch3d.currentValue !== "unchanged")
                    changes.visualization = batch3d.currentValue
                if (batch3dLine.currentValue !== "unchanged")
                    changes.linePosition = batch3dLine.currentValue
                if (batch3dWall.currentValue !== "unchanged")
                    changes.wallColor = batch3dWall.currentValue
                if (batchHeightEnabled.checked)
                    changes.fixedHeight = batchHeight.value
                if (batchScaleEnabled.checked)
                    changes.exaggeration = batchScale.value / 10
                if (batchSplit.currentValue !== "unchanged")
                    changes.split = { type: batchSplit.currentValue, interval: batchSplitInterval.value }
                if (batchWidth.currentValue !== "unchanged")
                    changes.width = batchWidth.currentValue === "custom"
                        ? String(batchCustomWidth.value) : batchWidth.currentValue
                if (batchAppearance.tracks.setBatchAppearance(batchAppearance.pendingFiles, changes)) {
                    batchAppearance.close()
                    batchAppearance.changesSaved()
                }
            }
        }
      }
    }
}
