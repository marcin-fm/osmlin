pragma Translator: "PlacePanel"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog

    objectName: "sharePlaceDialog"
    title: qsTr("Share location")
    modal: true
    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                    Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, parent.height - 2 * Kirigami.Units.largeSpacing)
    standardButtons: QQC.Dialog.Close

    required property point location
    required property string placeName
    required property string placeAddress
    required property int mapZoom
    required property string primaryCoordinateId
    required property string primaryCoordinates
    required property bool canCopyCoordinates

    signal copyRequested(string formatted)

    readonly property string shareLatitude: location.y.toFixed(5)
    readonly property string shareLongitude: location.x.toFixed(5)
    readonly property string shareGeoUrl: {
        const coordinates = shareLatitude + "," + shareLongitude
        let url = "geo:" + coordinates + "?z=" + mapZoom
        if (placeName.trim().length)
            url += "&q=" + encodeURIComponent(coordinates + "(" + placeName + ")")
                .replace(/\(/g, "%28").replace(/\)/g, "%29")
        return url
    }
    readonly property string shareMapUrl: "https://osmand.net/map?pin=" + shareLatitude + "," + shareLongitude
                                           + "#" + mapZoom + "/" + shareLatitude + "/" + shareLongitude
    readonly property string shareMessage: (placeName.length ? placeName + "\n" : "")
                                          + (placeAddress.length && placeAddress !== placeName ? placeAddress + "\n" : "")
                                          + qsTr("Location") + ": " + shareGeoUrl + "\n" + shareMapUrl

    function copyPrimaryCoordinates() {
        copyRequested(primaryCoordinateId === "builtin:ddd" ? "" : primaryCoordinates)
    }

    component ShareButton: QQC.Button {
        onActiveFocusChanged: {
            if (!activeFocus || (focusReason !== Qt.TabFocusReason && focusReason !== Qt.BacktabFocusReason))
                return
            const top = mapToItem(shareContent, 0, 0).y
            scroll.contentItem.contentY = Math.max(0, Math.min(
                Math.max(0, scroll.contentHeight - scroll.availableHeight),
                Math.max(top + height - scroll.availableHeight, Math.min(scroll.contentItem.contentY, top))))
        }
    }

    contentItem: QQC.ScrollView {
      id: scroll
      objectName: "sharePlaceScroll"
      contentWidth: availableWidth
      implicitHeight: shareContent.implicitHeight
      clip: true
      ColumnLayout {
        id: shareContent
        width: scroll.availableWidth
        QQC.Label {
            Layout.fillWidth: true
            text: dialog.shareMessage
            wrapMode: Text.WrapAnywhere
        }
        ShareButton {
            objectName: "copyPlaceShareMessage"
            text: qsTr("Copy message")
            onClicked: {
                dialog.copyRequested(dialog.shareMessage)
                dialog.close()
            }
        }
        ShareButton {
            objectName: "copyPlaceName"
            visible: dialog.placeName.trim().length > 0
            text: qsTr("Copy name")
            onClicked: {
                dialog.copyRequested(dialog.placeName)
                dialog.close()
            }
        }
        ShareButton {
            objectName: "copyPlaceAddress"
            visible: dialog.placeAddress.trim().length > 0
            text: qsTr("Copy address")
            onClicked: {
                dialog.copyRequested(dialog.placeAddress)
                dialog.close()
            }
        }
        ShareButton {
            objectName: "copyPlaceShareCoordinates"
            text: qsTr("Copy coordinates")
            enabled: dialog.canCopyCoordinates
            onClicked: {
                dialog.copyPrimaryCoordinates()
                dialog.close()
            }
        }
        ShareButton {
            objectName: "copyPlaceGeoLink"
            text: qsTr("Copy geo link")
            onClicked: {
                dialog.copyRequested(dialog.shareGeoUrl)
                dialog.close()
            }
        }
        ShareButton {
            objectName: "copyPlaceMapLink"
            text: qsTr("Copy map link")
            onClicked: {
                dialog.copyRequested(dialog.shareMapUrl)
                dialog.close()
            }
        }
      }
    }
}
