pragma Translator: "TracksPage"
import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: menu
    required property real pageWidth
    required property bool canExport
    required property bool canUpload
    required property bool canMove
    signal exportRequested()
    signal uploadRequested()
    signal moveRequested()
    signal appearanceRequested()
    signal activityRequested()
    signal deleteRequested()
    objectName: "selectedTracksMenu"
    title: qsTr("Selected tracks")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
    modal: true
    standardButtons: QQC.Dialog.Cancel
    contentItem: QQC.ScrollView {
      objectName: "selectedTracksMenuScroll"
      clip: true
      contentWidth: availableWidth
      ColumnLayout {
        width: parent.width
        QQC.ItemDelegate {
            objectName: "exportSelectedTracks"
            Layout.fillWidth: true
            text: qsTr("Export…")
            enabled: menu.canExport
            onClicked: { menu.close(); menu.exportRequested() }
        }
        QQC.ItemDelegate {
            objectName: "uploadSelectedTracksToOsm"
            Layout.fillWidth: true
            text: qsTr("Upload to OpenStreetMap…")
            visible: menu.canUpload
            onClicked: { menu.close(); menu.uploadRequested() }
        }
        QQC.ItemDelegate {
            objectName: "moveSelectedTracks"
            Layout.fillWidth: true
            text: qsTr("Move…")
            visible: menu.canMove
            onClicked: { menu.close(); menu.moveRequested() }
        }
        QQC.ItemDelegate {
            objectName: "setSelectedTrackAppearance"
            Layout.fillWidth: true
            text: qsTr("Change appearance…")
            onClicked: { menu.close(); menu.appearanceRequested() }
        }
        QQC.ItemDelegate {
            objectName: "setSelectedTrackActivity"
            Layout.fillWidth: true
            text: qsTr("Set activity…")
            onClicked: { menu.close(); menu.activityRequested() }
        }
        QQC.ItemDelegate {
            objectName: "deleteSelectedTracks"
            Layout.fillWidth: true
            text: qsTr("Delete…")
            onClicked: { menu.close(); menu.deleteRequested() }
        }
      }
    }
}
