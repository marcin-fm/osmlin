pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: coordinates
    objectName: "placeCoordinatesSection"

    required property bool compactLayout
    required property bool coordinatesExpanded
    required property string primaryCoordinateId
    required property string coordinateSummary
    required property bool canCopyCoordinates
    required property point location
    required property string primaryCoordinates
    required property string shareLatitude
    required property string shareLongitude
    required property string shareMapUrl
    property ApplicationProfiles profiles: null

    signal expansionRequested(bool expanded)
    signal copyRequested(string formatted)

    function copyPrimaryCoordinates() {
        copyRequested(primaryCoordinateId === "builtin:ddd" ? "" : primaryCoordinates)
    }

    QQC.Button {
        id: coordinateHeader
        objectName: "togglePlaceCoordinates"
        visible: coordinates.compactLayout
        Layout.fillWidth: true
        Layout.minimumHeight: 56
        leftPadding: 8
        rightPadding: 12
        topPadding: 6
        bottomPadding: 6
        flat: true
        text: coordinates.primaryCoordinateId.startsWith("epsg:")
              ? coordinates.primaryCoordinateId.toUpperCase() : qsTranslate("PlacePanel", "Coordinates")
        Accessible.name: text + ", " + coordinates.coordinateSummary
        Accessible.description: coordinates.coordinatesExpanded
            ? qsTranslate("PlacePanel", "Expanded") : qsTranslate("PlacePanel", "Collapsed")
        onClicked: coordinates.expansionRequested(!coordinates.coordinatesExpanded)
        onPressAndHold: {
            if (coordinates.canCopyCoordinates)
                coordinates.copyPrimaryCoordinates()
        }

        background: Rectangle {
            color: coordinates.coordinatesExpanded || coordinateHeader.down || coordinateHeader.visualFocus
                ? coordinateHeader.palette.alternateBase : "transparent"
        }

        contentItem: RowLayout {
            spacing: 8

            Kirigami.Icon {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                Layout.leftMargin: 4
                source: "qrc:/qt/qml/Osmlin/place-coordinates.svg"
                isMask: true
                color: coordinateHeader.palette.windowText
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                QQC.Label {
                    Layout.fillWidth: true
                    text: coordinateHeader.text
                    elide: Text.ElideRight
                }
                QQC.Label {
                    objectName: coordinates.compactLayout ? "placeCoordinates" : ""
                    Layout.fillWidth: true
                    text: coordinates.coordinateSummary
                    font.pixelSize: coordinateHeader.width < 240 ? 14 : 16
                    wrapMode: Text.Wrap
                }
            }
            Kirigami.Icon {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                source: "qrc:/qt/qml/Osmlin/drawer-chevron.svg"
                isMask: true
                color: coordinateHeader.palette.windowText
                rotation: coordinates.coordinatesExpanded ? 180 : 0
            }
        }
    }

    ColumnLayout {
        visible: coordinates.compactLayout && coordinates.coordinatesExpanded
        Layout.fillWidth: true
        spacing: 8

        CoordinateCopyRow {
            objectName: "copyShortPlaceCoordinates"
            value: coordinates.shareLatitude + " " + coordinates.shareLongitude
        }
        Repeater {
            model: coordinates.profiles?.coordinateFormatIds.slice(1) ?? []
            delegate: CoordinateCopyRow {
                required property string modelData
                objectName: coordinates.compactLayout ? "copyFormat-" + modelData : ""
                value: coordinates.profiles?.formatCoordinates(modelData, coordinates.location) ?? ""
                prefix: modelData.startsWith("epsg:") ? modelData.toUpperCase()
                    : coordinates.profiles?.coordinateFormatTitle(modelData) ?? ""
            }
        }
        CoordinateCopyRow {
            objectName: "copyPlaceCoordinatesMapLink"
            value: coordinates.shareMapUrl
        }
    }

    QQC.Label {
        objectName: coordinates.compactLayout ? "" : "placeCoordinates"
        visible: !coordinates.compactLayout
        Layout.fillWidth: true
        text: coordinates.coordinateSummary
        wrapMode: Text.Wrap
    }

    component CoordinateCopyRow: QQC.Button {
        id: copyRow
        required property string value
        property string prefix
        Layout.fillWidth: true
        Layout.leftMargin: 56
        Layout.rightMargin: Kirigami.Units.smallSpacing
        Layout.minimumHeight: 40
        padding: 8
        text: value || "—"
        enabled: value.length > 0
        Accessible.name: prefix ? qsTranslate("PlacePanel", "Copy %1: %2").arg(prefix).arg(text)
                                : qsTranslate("PlacePanel", "Copy %1").arg(text)
        onClicked: coordinates.copyRequested(value)
        background: Rectangle {
            radius: 4
            color: copyRow.down || copyRow.visualFocus ? copyRow.palette.midlight : copyRow.palette.button
            border.color: copyRow.palette.mid
        }
        contentItem: ColumnLayout {
            spacing: 4
            QQC.Label {
                objectName: "coordinateCopyFormat"
                visible: text.length > 0
                Layout.fillWidth: true
                text: copyRow.prefix ? copyRow.prefix + ":" : ""
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "coordinateCopyValue"
                Layout.fillWidth: true
                text: copyRow.text
                color: copyRow.enabled ? copyRow.palette.link : copyRow.palette.disabled.buttonText
                wrapMode: Text.Wrap
            }
        }
    }
}
