pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "panoramaxPictureDialog"
    property var picture: ({})
    property string provider: "Panoramax"
    property StreetImageryLayer layer
    property var mapView
    property int photoRevision: 0
    property bool photoRequested: false
    property int imageryRevision: 0
    signal pictureAboutToOpen()
    function openPicture(pictureId) {
        const selectedPicture = layer?.pictureDetails(pictureId)
        if (!selectedPicture?.id)
            return
        pictureAboutToOpen()
        picture = selectedPicture
        open()
    }
    readonly property var previousPicture: {
        const revision = imageryRevision
        return layer ? layer.sequenceNeighbor(picture.id ?? "", -1) : ({})
    }
    readonly property var nextPicture: {
        const revision = imageryRevision
        return layer ? layer.sequenceNeighbor(picture.id ?? "", 1) : ({})
    }
    Connections {
        target: dialog.layer
        function onFeaturesChanged() { dialog.imageryRevision++ }
        function onStatusChanged() { dialog.imageryRevision++ }
        function onSequenceChanged() { dialog.imageryRevision++; dialog.photoRevision++ }
        function onFiltersChanged() { dialog.imageryRevision++ }
    }
    onOpened: {
        photoRequested = true
        photoRevision++
        if (layer)
            layer.loadSequence(picture.id ?? "")
        const coordinate = picture.coordinate
        if (mapView && coordinate && coordinate.isValid)
            mapView.showPlace(Qt.point(coordinate.longitude, coordinate.latitude))
    }
    onClosed: photoRequested = false
    onPictureChanged: {
        photoRevision++
        if (opened && layer)
            layer.loadSequence(picture.id ?? "")
        const coordinate = picture.coordinate
        if (opened && mapView && coordinate && coordinate.isValid)
            mapView.showPlace(Qt.point(coordinate.longitude, coordinate.latitude))
    }
    title: provider
    modal: true
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                    Kirigami.Units.gridUnit * 22)
    standardButtons: QQC.Dialog.Close

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Image {
            id: photo
            objectName: "imageryPhoto"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 12
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: true
            source: {
                const revision = dialog.photoRevision
                return dialog.photoRequested && dialog.layer
                        ? dialog.layer.photoUrl(dialog.picture.id ?? "") : ""
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            objectName: "imageryPhotoStatus"
            visible: photo.status !== Image.Ready
            wrapMode: Text.Wrap
            text: photo.status === Image.Loading ? qsTr("Loading photo…")
                  : photo.status === Image.Error ? qsTr("Could not load the photo. Check your connection and retry.")
                  : qsTr("An embedded photo is unavailable for this provider.")
        }
        QQC.Button {
            objectName: "retryImageryPhoto"
            visible: photo.status === Image.Error
            text: qsTr("Retry photo")
            onClicked: {
                dialog.photoRequested = false
                Qt.callLater(() => { dialog.photoRequested = true; dialog.photoRevision++ })
            }
        }

        QQC.Label {
            Layout.fillWidth: true
            text: dialog.picture.panorama ? qsTr("360° street imagery") : qsTr("Street imagery")
            wrapMode: Text.Wrap
        }
        QQC.Label {
            objectName: "imageryCaptureDate"
            Layout.fillWidth: true
            visible: dialog.picture.hasCaptureDate === true
            text: visible ? Qt.formatDateTime(dialog.picture.capturedAt, Locale.ShortFormat) : ""
            wrapMode: Text.Wrap
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: typeof dialog.picture.heading === "number"
            text: visible ? qsTr("Direction: %1°").arg(Math.round(dialog.picture.heading)) : ""
        }
        QQC.Label {
            Layout.fillWidth: true
            objectName: "imagerySequenceStatus"
            text: {
                const revision = dialog.imageryRevision
                return dialog.layer ? dialog.layer.sequenceStatus(dialog.picture.id ?? "") : qsTr("Sequence navigation is unavailable.")
            }
            wrapMode: Text.Wrap
        }
        QQC.Button {
            objectName: "retryImagerySequence"
            visible: dialog.layer !== null
            text: qsTr("Retry sequence")
            onClicked: dialog.layer.retrySequence(dialog.picture.id ?? "")
        }
        RowLayout {
            QQC.Button {
                objectName: "previousImageryPicture"
                text: qsTr("Previous")
                enabled: !!dialog.previousPicture.id
                onClicked: dialog.picture = dialog.previousPicture
            }
            QQC.Button {
                objectName: "nextImageryPicture"
                text: qsTr("Next")
                enabled: !!dialog.nextPicture.id
                onClicked: dialog.picture = dialog.nextPicture
            }
        }
        QQC.Button {
            objectName: "open" + dialog.provider + "Picture"
            text: qsTr("View on %1").arg(dialog.provider)
            icon.name: "internet-web-browser"
            enabled: !!dialog.picture.url
            onClicked: Qt.openUrlExternally(dialog.picture.url)
        }
    }
}
