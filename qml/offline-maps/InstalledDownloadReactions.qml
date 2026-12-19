import QtQuick
import Osmlin

Item {
    id: owner

    required property var downloads
    required property var mapView

    signal fontInstalled()
    signal fontRemoved()

    visible: false

    Connections {
        target: owner.downloads

        function onMapInstalled(file) {
            const path = file.toString()
            const lowerPath = path.toLowerCase()

            if (lowerPath.endsWith(".otf"))
                owner.fontInstalled()

            if (lowerPath.endsWith(".sqlitedb")) {
                for (const role of [MapView.BaseRaster, MapView.OverlayRaster, MapView.UnderlayRaster]) {
                    if (owner.mapView.localRasterSource(role).toString() === path)
                        owner.mapView.setLocalRasterSource(role, file)
                }
            }

            if (lowerPath.endsWith(".obf") && !lowerPath.endsWith(".travel.obf"))
                owner.mapView.activateInstalledMap(file)
        }

        function onMapRemoved(file) {
            const path = file.toString()
            const lowerPath = path.toLowerCase()

            if (lowerPath.endsWith(".otf"))
                owner.fontRemoved()

            if (lowerPath.endsWith(".sqlitedb")) {
                for (const role of [MapView.BaseRaster, MapView.OverlayRaster, MapView.UnderlayRaster]) {
                    if (owner.mapView.localRasterSource(role).toString() === path)
                        owner.mapView.setLocalRasterSource(role, "")
                }
            }

            if (lowerPath.endsWith(".obf") && !lowerPath.endsWith(".travel.obf"))
                owner.mapView.deactivateInstalledMap(file)
        }
    }
}
