import QtQuick
import Osmlin

Item {
    id: providerOwner

    required property StreetImageryLayer imageryLayer
    required property var mapView
    required property bool active
    required property string provider
    required property string dialogObjectName

    signal pictureAboutToOpen()

    Binding {
        target: providerOwner.imageryLayer
        property: "enabled"
        value: providerOwner.active
        when: providerOwner.imageryLayer !== null
        restoreMode: Binding.RestoreNone
    }

    Connections {
        target: providerOwner.mapView

        function onPanoramaxPictureSelected(id) {
            if (providerOwner.provider === "Panoramax")
                pictureDialog.openPicture(id)
        }

        function onMapillaryPictureSelected(id) {
            if (providerOwner.provider === "Mapillary")
                pictureDialog.openPicture(id)
        }
    }

    PanoramaxPictureDialog {
        id: pictureDialog
        objectName: providerOwner.dialogObjectName
        layer: providerOwner.imageryLayer
        mapView: providerOwner.mapView
        provider: providerOwner.provider
        onPictureAboutToOpen: providerOwner.pictureAboutToOpen()
    }
}
