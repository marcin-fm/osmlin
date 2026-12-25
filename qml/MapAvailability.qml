pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami

Item {
    id: availability

    required property var mapView
    required property var location
    required property bool compactLayout
    required property var downloads
    required property var downloadsAction
    required property var mapFilePickerAction

    readonly property bool available: mapView.mapAvailable
    readonly property bool hasError: mapView.error.length > 0
    readonly property string statusText: hasError ? mapView.error : (location ? location.message : "")
    readonly property alias statusMessageItem: mapMessage

    Rectangle {
        objectName: "emptyMapBackground"
        anchors.fill: parent
        visible: !availability.available
        color: Kirigami.Theme.backgroundColor
    }

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, implicitWidth)
        visible: !availability.available
        icon.name: "document-open"
        text: qsTr("Open an offline map")
        explanation: qsTr("Download a region or open an existing OsmAnd .obf file.")
        helpfulAction: availability.downloads
                       ? availability.downloadsAction : availability.mapFilePickerAction
    }

    Kirigami.InlineMessage {
        id: mapMessage
        objectName: "mapStatusMessage"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Kirigami.Units.largeSpacing
        anchors.rightMargin: Kirigami.Units.largeSpacing
        anchors.topMargin: availability.compactLayout ? 120 : Kirigami.Units.largeSpacing
        visible: availability.statusText.length > 0
        type: availability.hasError ? Kirigami.MessageType.Error : Kirigami.MessageType.Information
        text: availability.statusText
        Accessible.role: availability.hasError ? Accessible.AlertMessage : Accessible.StaticText
        Accessible.name: text
    }
}
